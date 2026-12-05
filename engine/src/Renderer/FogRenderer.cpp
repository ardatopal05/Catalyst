#include "Renderer/FogRenderer.h"
#include "Catalyst/Scene/Scene.h"
#include "Core/Profiler.h"
#include "Renderer/RenderView.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

using namespace Catalyst;

namespace {
	template<typename T>
	uint64_t handleKey(Handle<T> handle) {
		return (static_cast<uint64_t>(handle.generation) << 32) | handle.index;
	}

	// AerialPerspective.hlsl'deki AerialPerspectivePush ile aynı düzen.
	struct AerialPerspectivePush {
		AtmosphereParams atmosphere;
		glm::vec4 sunIlluminance;	// rgb, w: sahnenin bir metresi kaç km
		glm::vec4 sunDirection;		// xyz: güneşe doğru, w: kameranın yüksekliği (km)
		glm::vec4 params;			// x: LUT'un mesafesi (m)
	};
	static_assert(sizeof(AerialPerspectivePush) == 128);

	constexpr uint64_t StateReleaseFrames = 300;
	constexpr float MinFalloff = 0.01f;

	float halton(uint32_t index, uint32_t base) {
		float result = 0.0f;
		float fraction = 1.0f;
		while (index > 0) {
			fraction /= static_cast<float>(base);
			result += fraction * static_cast<float>(index % base);
			index /= base;
		}
		return result;
	}

	glm::vec3 linearColor(const Color& color) {
		const Color linear = color.toLinear();
		return { linear.r, linear.g, linear.b };
	}

	uint32_t groups(uint32_t size) { return (size + 7) / 8; }
}

size_t FogRenderer::SetKeyHash::operator()(const SetKey& key) const {
	uint64_t hash = (static_cast<uint64_t>(key.kind) + 1) * 0x9E3779B97F4A7C15ull;
	for (const uint64_t value : { key.a, key.b, key.c })
		hash = (hash ^ value) * 0xBF58476D1CE4E5B9ull + (hash >> 29);
	return static_cast<size_t>(hash);
}

FogRenderer::FogRenderer(RHI::Device& device, RHI::Format colorFormat) : m_device(device) {
	CATALYST_PROFILE_FUNCTION();
	const auto compute = [&](const char* path, const char* entry, const char* name, RHI::ShaderHandle& shader, RHI::ComputePipelineHandle& pipeline) {
		shader = device.createShader({ .path = path, .debugName = name, .computeEntry = entry });
		pipeline = device.createComputePipeline({ .shader = shader, .debugName = name });
	};
	compute("engine://shaders/Fog.hlsl", "ScatteringMain", "FogScattering", m_scatteringShader, m_scatteringPipeline);
	compute("engine://shaders/Fog.hlsl", "IntegrateMain", "FogIntegrate", m_integrateShader, m_integratePipeline);
	compute("engine://shaders/AerialPerspective.hlsl", "AerialPerspectiveMain", "AerialPerspective", m_aerialShader, m_aerialPipeline);

	m_applyShader = device.createShader({ .path = "engine://shaders/Fog.hlsl", .fragmentEntry = "PSApply", .debugName = "Fog" });
	RHI::GraphicsPipelineDesc desc;
	desc.shader = m_applyShader;
	desc.rasterizer.cullMode = RHI::CullMode::None;
	desc.depthStencil = { .depthTest = false, .depthWrite = false };
	// hedef = saçılan ışık + geçirgenlik x hedef
	desc.blend = { .enabled = true, .srcColor = RHI::BlendFactor::One, .dstColor = RHI::BlendFactor::SrcAlpha, .colorOp = RHI::BlendOp::Add,
		.srcAlpha = RHI::BlendFactor::Zero, .dstAlpha = RHI::BlendFactor::One, .alphaOp = RHI::BlendOp::Add };
	desc.colorFormats = { colorFormat };
	desc.debugName = "Fog";
	m_applyPipeline = device.createGraphicsPipeline(desc);

	// Sis kapalı görünümlerin frame set'i için: önünde hava yok (saçılan 0, geçirgenlik 1; yarım duyarlıklı 1 = 0x3C00).
	const std::array<uint16_t, 4> empty{ 0, 0, 0, 0x3C00 };
	m_defaultVolume = device.createTexture({ .format = VolumeFormat, .debugName = "EmptyFogVolume", .dimension = RHI::TextureDimension::Texture3D },
		std::as_bytes(std::span(empty)));
}

FogRenderer::~FogRenderer() {
	for (ViewState& state : m_states)
		destroyState(state);
	for (auto& [key, cached] : m_sets)
		m_device.destroyResourceSet(cached.set);
	m_device.destroyTexture(m_defaultVolume);
	m_device.destroyPipeline(m_applyPipeline);
	for (const RHI::ComputePipelineHandle pipeline : { m_scatteringPipeline, m_integratePipeline, m_aerialPipeline })
		m_device.destroyPipeline(pipeline);
	for (const RHI::ShaderHandle shader : { m_scatteringShader, m_integrateShader, m_aerialShader, m_applyShader })
		m_device.destroyShader(shader);
}

float FogRenderer::sliceCoordinate(float viewDepth, float distance) {
	return std::log2(1.0f + std::max(viewDepth, 0.0f) * SliceDistribution / distance) / std::log2(1.0f + SliceDistribution);
}

float FogRenderer::sliceDepth(float coordinate, float distance) {
	return (std::exp2(coordinate * std::log2(1.0f + SliceDistribution)) - 1.0f) * distance / SliceDistribution;
}

float FogRenderer::densityAt(float density, float height, float falloff, float y) {
	return density * std::exp(-std::max(y - height, 0.0f) / std::max(falloff, MinFalloff));
}

float FogRenderer::heightFogOpticalDepth(float density, float height, float falloff, float y0, float v, float t0, float t1) {
	// Fog.hlsli'deki fogOpticalDepth ile aynı.
	if (t1 <= t0)
		return 0.0f;
	const float k = 1.0f / std::max(falloff, MinFalloff);
	if (std::abs(v) < 1.0e-5f)
		return densityAt(density, height, falloff, y0) * (t1 - t0);
	const float crossing = std::clamp((height - y0) / v, t0, t1);
	float belowLength, aboveStart, aboveEnd;
	if (v > 0.0f) {
		belowLength = crossing - t0;
		aboveStart = crossing;
		aboveEnd = t1;
	}
	else {
		aboveStart = t0;
		aboveEnd = crossing;
		belowLength = t1 - crossing;
	}
	float opticalDepth = density * belowLength;
	if (aboveEnd > aboveStart) {
		const float a = std::exp(-std::max(y0 + v * aboveStart - height, 0.0f) * k);
		const float x = v * k * (aboveEnd - aboveStart);
		if (std::abs(x) < 1.0e-3f)
			opticalDepth += density * a * (aboveEnd - aboveStart) * (1.0f - 0.5f * x);
		else
			opticalDepth += density * (a - std::exp(-std::max(y0 + v * aboveEnd - height, 0.0f) * k)) / (v * k);
	}
	return opticalDepth;
}

glm::vec3 FogRenderer::jitter(uint32_t frame) {
	const uint32_t index = frame % 16 + 1;
	return { halton(index, 3) - 0.5f, halton(index, 5) - 0.5f, halton(index, 2) - 0.5f };
}

FogRenderer::ViewState& FogRenderer::getState(const char* name) {
	auto it = std::find_if(m_states.begin(), m_states.end(), [&](const ViewState& state) { return state.name == name; });
	if (it == m_states.end()) {
		it = m_states.emplace(m_states.end());
		it->name = name;
	}
	return *it;
}

void FogRenderer::destroyState(ViewState& state) {
	for (uint32_t i = 0; i < 2; ++i) {
		m_device.destroyResourceSet(state.sets[i]);
		m_device.destroyTexture(state.volumes[i]);
		state.sets[i] = {};
		state.volumes[i] = {};
	}
	state.valid = false;
}

void FogRenderer::releaseUnused() {
	const uint64_t frame = m_device.getFrameNumber();
	if (m_releasedFrame == frame)
		return;
	m_releasedFrame = frame;
	std::erase_if(m_states, [&](ViewState& state) {
		const bool unused = state.lastFrame == UINT64_MAX || frame > state.lastFrame + StateReleaseFrames;
		if (unused)
			destroyState(state);
		return unused;
	});
	std::erase_if(m_sets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});
}

RHI::ResourceSetHandle FogRenderer::getSet(SetKind kind, RHI::TextureHandle a, RHI::TextureHandle b, RHI::TextureHandle c) {
	const SetKey key{ handleKey(a), handleKey(b), handleKey(c), kind };
	auto it = m_sets.find(key);
	if (it == m_sets.end()) {
		RHI::ResourceSetDesc desc;
		switch (kind) {
		case SetKind::Integrate:	// t0 bu frame'in ızgarası -> u0 birikmiş
			desc.textures = { { .binding = 0, .texture = a } };
			desc.storageTextures = { { .binding = 0, .texture = b } };
			desc.debugName = "FogIntegrate";
			break;
		case SetKind::AerialPerspective:	// t1 geçirgenlik, t2 çoklu saçılma -> u0 LUT
			desc.textures = { { .binding = 1, .texture = a }, { .binding = 2, .texture = b } };
			desc.storageTextures = { { .binding = 0, .texture = c } };
			desc.debugName = "AerialPerspective";
			break;
		case SetKind::Apply:	// t3 sahnenin derinliği
			desc.textures = { { .binding = 3, .texture = a } };
			desc.debugName = "Fog";
			break;
		}
		it = m_sets.emplace(key, CachedSet{ m_device.createResourceSet(desc), 0 }).first;
	}
	it->second.lastUsedFrame = m_device.getFrameNumber();
	return it->second.set;
}

void FogRenderer::prepare(const Scene& scene, const RenderView& view, bool atmosphereSky, FogUniforms& uniforms) {
	CATALYST_PROFILE_FUNCTION();
	releaseUnused();
	if (m_backendGeneration != m_device.getBackendGeneration()) {
		// Cihaz yeniden kuruldu: ızgaraların içeriği gitti.
		m_backendGeneration = m_device.getBackendGeneration();
		for (ViewState& state : m_states)
			state.valid = false;
	}
	const Environment& environment = scene.getEnvironment();
	uniforms = {};
	uniforms.viewportSize = glm::vec4(static_cast<float>(view.width), static_cast<float>(view.height), 1.0f / static_cast<float>(view.width),
		1.0f / static_cast<float>(view.height));
	uniforms.cameraPlanes = glm::vec4(view.nearPlane, view.farPlane, view.orthographic ? 1.0f : 0.0f, 0.0f);
	m_fog = environment.fog && environment.fogDensity > 0.0f;
	m_volumetric = m_fog && environment.fogLightShafts;
	m_aerial = atmosphereSky && environment.aerialPerspective > 0.0f;
	m_state = nullptr;
	if (m_fog) {
		uniforms.density = glm::vec4(std::min(environment.fogDensity, 10.0f), environment.fogHeight, 1.0f / std::max(environment.fogFalloff, MinFalloff),
			std::clamp(environment.fogSunGlow, 0.0f, 0.95f));
		uniforms.color = glm::vec4(linearColor(environment.fogColor), 1.0f);
	}
	if (m_aerial) {
		m_aerialDistance = std::max(view.farPlane, 1.0f);
		m_aerialScale = std::min(environment.aerialPerspective, 1000.0f) * 0.001f;
		uniforms.aerialPerspective = glm::vec4(1.0f, m_aerialDistance, static_cast<float>(AerialPerspectiveSize), 0.0f);
	}
	if (!m_volumetric)
		return;

	const float distance = std::min(VolumeDistance, view.farPlane);
	uniforms.volume = glm::vec4(distance, SliceDistribution / distance, 1.0f / std::log2(1.0f + SliceDistribution), static_cast<float>(SliceCount));

	// Görünümün ızgarası ve önceki frame'i.
	ViewState& state = getState(view.name);
	m_state = &state;
	const uint32_t width = (view.width + TileSize - 1) / TileSize;
	const uint32_t height = (view.height + TileSize - 1) / TileSize;
	if (state.width != width || state.height != height || !state.volumes[0].isValid()) {
		destroyState(state);
		state.width = width;
		state.height = height;
		for (uint32_t i = 0; i < 2; ++i) {
			state.volumes[i] = m_device.createTexture({ .width = width, .height = height, .format = VolumeFormat,
				.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::Storage, .recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("FogScattering.{}", view.name), .dimension = RHI::TextureDimension::Texture3D, .depth = SliceCount });
		}
		for (uint32_t i = 0; i < 2; ++i) {
			state.sets[i] = m_device.createResourceSet({
				.textures = { { .binding = 0, .texture = state.volumes[i ^ 1] } },
				.debugName = "FogScattering",
				.storageTextures = { { .binding = 0, .texture = state.volumes[i] } },
			});
		}
	}
	const uint64_t frame = m_device.getFrameNumber();
	const glm::mat4 viewProjection = view.getGpuViewProjection();
	const glm::vec3 forward = glm::normalize(-glm::vec3(view.view[0][2], view.view[1][2], view.view[2][2]));
	const glm::vec4 settings[3] = { uniforms.density, uniforms.color, uniforms.volume };
	// Geçmiş: aynı sahnenin bir önceki frame'i, aynı ayarlarla.
	const bool history = state.valid && state.scene == &scene && state.lastFrame + 1 == frame
		&& std::equal(std::begin(settings), std::end(settings), std::begin(state.settings));
	m_push.previousViewProjection = state.viewProjection;
	m_push.previousCamera = glm::vec4(state.position, history ? HistoryWeight : 0.0f);
	m_push.previousForward = glm::vec4(state.forward, 0.0f);
	m_push.jitter = glm::vec4(history ? jitter(state.frameCount) : glm::vec3(0.0f), 0.0f);
	m_push.grid = glm::uvec4(width, height, SliceCount, 0u);

	state.scene = &scene;
	state.current ^= 1;
	state.viewProjection = viewProjection;
	state.position = view.cameraPosition;
	state.forward = forward;
	std::copy(std::begin(settings), std::end(settings), std::begin(state.settings));
	state.lastFrame = frame;
	state.frameCount = history ? state.frameCount + 1 : 0;
	state.valid = true;
}

FogRenderer::ViewFog FogRenderer::addPasses(RenderGraph& graph, const PassInputs& inputs) {
	ViewFog fog;
	fog.apply = m_fog || m_aerial;
	if (m_volumetric && m_state) {
		const ViewState& state = *m_state;
		const RHI::TextureDesc& desc = *m_device.getTextureDesc(state.volumes[0]);
		const RGTexture scattering = graph.importTexture("FogScattering", state.volumes[state.current], desc);
		const RGTexture history = graph.importTexture("FogHistory", state.volumes[state.current ^ 1], desc);
		graph.addPass("FogScattering", RGPassType::Compute).sample(history).storageWrite(scattering)
			.sample(inputs.shadowCascades).sample(inputs.shadowAtlas).read(inputs.skyDiffuse)
			.execute([this, push = m_push, set = state.sets[state.current], frameSet = inputs.shadowFrameSet](RGContext& context) {
				context.commandList.setComputePipeline(m_scatteringPipeline);
				context.commandList.bindResourceSet(0, frameSet(context));
				context.commandList.bindResourceSet(1, set);
				context.commandList.pushConstants(push);
				context.commandList.dispatch(groups(push.grid.x), groups(push.grid.y), push.grid.z);
			});
		fog.volume = graph.createTexture({ .name = "FogVolume", .width = state.width, .height = state.height, .format = VolumeFormat,
			.dimension = RHI::TextureDimension::Texture3D, .depth = SliceCount });
		graph.addPass("FogIntegrate", RGPassType::Compute).sample(scattering).storageWrite(fog.volume)
			.execute([this, push = m_push, scattering, volume = fog.volume, frameSet = inputs.frameSet](RGContext& context) {
				context.commandList.setComputePipeline(m_integratePipeline);
				context.commandList.bindResourceSet(0, frameSet);
				context.commandList.bindResourceSet(1, getSet(SetKind::Integrate, context.getTexture(scattering), context.getTexture(volume)));
				context.commandList.pushConstants(push);
				context.commandList.dispatch(groups(push.grid.x), groups(push.grid.y));
			});
	}
	if (m_aerial && inputs.transmittance.isValid() && inputs.multiScattering.isValid()) {
		AerialPerspectivePush push{};
		push.atmosphere = inputs.atmosphere;
		push.sunIlluminance = glm::vec4(inputs.sunIlluminance, m_aerialScale);
		push.sunDirection = glm::vec4(inputs.sunDirection, inputs.altitudeKm);
		push.params = glm::vec4(m_aerialDistance, 0.0f, 0.0f, 0.0f);
		fog.aerialPerspective = graph.createTexture({ .name = "AerialPerspective", .width = AerialPerspectiveSize, .height = AerialPerspectiveSize,
			.format = VolumeFormat, .dimension = RHI::TextureDimension::Texture3D, .depth = AerialPerspectiveSize });
		graph.addPass("AerialPerspective", RGPassType::Compute).sample(inputs.transmittance).sample(inputs.multiScattering)
			.storageWrite(fog.aerialPerspective)
			.execute([this, push, inputs, output = fog.aerialPerspective](RGContext& context) {
				context.commandList.setComputePipeline(m_aerialPipeline);
				context.commandList.bindResourceSet(0, inputs.frameSet);
				context.commandList.bindResourceSet(1, getSet(SetKind::AerialPerspective, context.getTexture(inputs.transmittance),
					context.getTexture(inputs.multiScattering), context.getTexture(output)));
				context.commandList.pushConstants(push);
				context.commandList.dispatch(groups(AerialPerspectiveSize), groups(AerialPerspectiveSize));
			});
	}
	return fog;
}

void FogRenderer::addApplyPass(RenderGraph& graph, const ViewFog& fog, RGTexture color, RGTexture depth, const SetFunction& litFrameSet,
	std::initializer_list<RGTexture> frameTextures, RGBuffer frameBuffer) {
	if (!fog.apply)
		return;
	auto pass = graph.addPass("Fog");
	pass.color(color, RHI::LoadOp::Load).sample(depth);
	if (fog.volume.isValid())
		pass.sample(fog.volume);
	if (fog.aerialPerspective.isValid())
		pass.sample(fog.aerialPerspective);
	for (const RGTexture texture : frameTextures)
		if (texture.isValid())
			pass.sample(texture);
	if (frameBuffer.isValid())
		pass.read(frameBuffer);
	pass.execute([this, depth, litFrameSet](RGContext& context) {
		context.commandList.setPipeline(m_applyPipeline);
		context.commandList.bindResourceSet(0, litFrameSet(context));
		context.commandList.bindResourceSet(1, getSet(SetKind::Apply, context.getTexture(depth)));
		context.commandList.draw(3);
	});
}
