#include "Renderer/SkyRenderer.h"
#include "Asset/AssetManager.h"
#include "Catalyst/Scene/Scene.h"
#include "Core/Profiler.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

using namespace Catalyst;

namespace {
	template<typename T>
	uint64_t handleKey(Handle<T> handle) {
		return (static_cast<uint64_t>(handle.generation) << 32) | handle.index;
	}

	// Atmosphere.hlsl'deki AtmospherePush ile aynı düzen.
	struct AtmospherePush {
		AtmosphereParams atmosphere;
		glm::vec4 sunDirection;		// xyz: güneşe doğru, w: gözlemcinin yüksekliği (km)
		glm::vec4 sunIlluminance;	// rgb
		glm::vec4 output;			// x: çıktının kenarı, y: panoramanın dönüşü (radyan), z: panoramanın mip'i
	};
	static_assert(sizeof(AtmospherePush) == 128);

	// EnvironmentLighting.hlsl'deki FilterPush ile aynı düzen.
	struct FilterPush {
		uint32_t outputSize;
		uint32_t sourceSize;
		float roughness;
		uint32_t sampleCount;
		float shLod;
		uint32_t shSize;
		float padding[2];
	};
	static_assert(sizeof(FilterPush) == 32);

	constexpr uint32_t TransmittanceWidth = 256, TransmittanceHeight = 64;	// Atmosphere.hlsli
	constexpr uint32_t MultiScatteringSize = 32;
	constexpr uint32_t SkyViewWidth = 192, SkyViewHeight = 108;
	constexpr uint32_t SpecularSamples = 64;
	constexpr uint32_t SHSourceMip = 3;		// 32 x 32 yüz: harmonikler için yeterli
	constexpr float Pi = 3.14159265358979f;
	// Güneş bu kadar dönmeden ya da ışığı bu kadar değişmeden gökyüzü ışığı yeniden hesaplanmaz.
	const float ProbeSunCos = std::cos(0.25f * Pi / 180.0f);
	constexpr float ProbeRadianceTolerance = 0.01f;
	constexpr uint64_t ProbeReleaseFrames = 600;

	uint32_t groups(uint32_t size) { return (size + 7) / 8; }
}

size_t SkyRenderer::SetKeyHash::operator()(const SetKey& key) const {
	uint64_t hash = (static_cast<uint64_t>(key.kind) << 8 | key.mip) * 0x9E3779B97F4A7C15ull;
	hash = (hash ^ key.texture) * 0xBF58476D1CE4E5B9ull + (hash >> 29);
	return static_cast<size_t>(hash);
}

SkyRenderer::SkyRenderer(RHI::Device& device, AssetManager& assets, RHI::Format colorFormat, RHI::Format depthFormat) : m_device(device), m_assets(assets) {
	CATALYST_PROFILE_FUNCTION();
	m_linearClamp = device.createSampler({
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "LinearClamp",
	});
	m_equirectSampler = device.createSampler({
		.addressU = RHI::AddressMode::Repeat, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "Panorama",
	});

	const auto compute = [&](const char* path, const char* entry, const char* name, RHI::ShaderHandle& shader, RHI::ComputePipelineHandle& pipeline) {
		shader = device.createShader({ .path = path, .debugName = name, .computeEntry = entry });
		pipeline = device.createComputePipeline({ .shader = shader, .debugName = name });
	};
	compute("engine://shaders/Atmosphere.hlsl", "TransmittanceMain", "Transmittance", m_transmittanceShader, m_transmittancePipeline);
	compute("engine://shaders/Atmosphere.hlsl", "MultiScatteringMain", "MultiScattering", m_multiScatteringShader, m_multiScatteringPipeline);
	compute("engine://shaders/Atmosphere.hlsl", "SkyViewMain", "SkyView", m_skyViewShader, m_skyViewPipeline);
	compute("engine://shaders/Atmosphere.hlsl", "SkyCaptureMain", "SkyCapture", m_captureShader, m_capturePipeline);
	compute("engine://shaders/Atmosphere.hlsl", "SkyCaptureTextureMain", "SkyCapture.Texture", m_captureTextureShader, m_captureTexturePipeline);
	compute("engine://shaders/EnvironmentLighting.hlsl", "SpecularFilterMain", "SpecularFilter", m_specularFilterShader, m_specularFilterPipeline);
	compute("engine://shaders/EnvironmentLighting.hlsl", "DiffuseSHMain", "DiffuseSH", m_diffuseSHShader, m_diffuseSHPipeline);

	constexpr const char* backgroundEntries[] = { "PSAtmosphere", "PSTexture" };
	for (uint32_t i = 0; i < 2; ++i) {
		m_backgroundShaders[i] = device.createShader({ .path = "engine://shaders/Sky.hlsl", .fragmentEntry = backgroundEntries[i],
			.debugName = i == 0 ? "Sky.Atmosphere" : "Sky.Texture" });
		RHI::GraphicsPipelineDesc desc;
		desc.shader = m_backgroundShaders[i];
		desc.rasterizer.cullMode = RHI::CullMode::None;
		// Üçgen uzak düzlemde (derinlik 0): yalnızca temizlenmiş (hiçbir şeyin çizilmediği) pikseller geçer.
		desc.depthStencil = { .depthTest = true, .depthWrite = false, .depthCompare = RHI::CompareOp::GreaterOrEqual };
		desc.colorFormats = { colorFormat };
		desc.depthFormat = depthFormat;
		desc.debugName = i == 0 ? "Sky.Atmosphere" : "Sky.Texture";
		m_backgroundPipelines[i] = device.createGraphicsPipeline(desc);
	}

	// GPU'da üretilen texture'lar: cihaz yeniden kurulunca yeniden hesaplanır (m_backendGeneration).
	const auto storageTexture = [&](uint32_t width, uint32_t height, const char* name) {
		return device.createTexture({ .width = width, .height = height, .format = RHI::Format::R16G16B16A16_Float,
			.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::Storage, .recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = name });
	};
	m_transmittance = storageTexture(TransmittanceWidth, TransmittanceHeight, "Transmittance");
	m_multiScattering = storageTexture(MultiScatteringSize, MultiScatteringSize, "MultiScattering");
	m_captureSkyView = storageTexture(SkyViewWidth, SkyViewHeight, "SkyCaptureView");
	m_captureSkyViewSet = device.createResourceSet({
		.textures = { { .binding = 0, .texture = m_transmittance }, { .binding = 1, .texture = m_multiScattering } },
		.samplers = { { .binding = 0, .sampler = m_linearClamp } },
		.debugName = "SkyCaptureView",
		.storageTextures = { { .binding = 0, .texture = m_captureSkyView } },
	});
	m_transmittanceSet = device.createResourceSet({ .debugName = "Transmittance", .storageTextures = { { .binding = 0, .texture = m_transmittance } } });
	m_multiScatteringSet = device.createResourceSet({
		.textures = { { .binding = 0, .texture = m_transmittance } },
		.samplers = { { .binding = 0, .sampler = m_linearClamp } },
		.debugName = "MultiScattering",
		.storageTextures = { { .binding = 0, .texture = m_multiScattering } },
	});

	m_probes.reserve(MaxProbes);	// pass'ler probe'ları adresiyle tutar
	m_captureMips = RHI::calculateMipLevels(CaptureSize, CaptureSize);
	m_captureCube = device.createTexture({ .width = CaptureSize, .height = CaptureSize, .mipLevels = m_captureMips, .format = RHI::Format::R16G16B16A16_Float,
		.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::Storage, .recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "SkyCapture",
		.dimension = RHI::TextureDimension::TextureCube, .arrayLayers = 6 });
	for (uint32_t mip = 0; mip < m_captureMips; ++mip) {
		m_captureSets.push_back(device.createResourceSet({
			.textures = { { .binding = 3, .texture = m_captureSkyView } },
			.samplers = { { .binding = 0, .sampler = m_linearClamp } },
			.debugName = "SkyCapture",
			.storageTextures = { { .binding = 1, .texture = m_captureCube, .mipLevel = mip } },
		}));
	}

	// Gökyüzü ışığı olmayan görünümler için.
	const std::array<uint16_t, 6 * 4> black{};
	m_blackCube = device.createTexture({ .width = 1, .height = 1, .format = RHI::Format::R16G16B16A16_Float, .debugName = "BlackCube",
		.dimension = RHI::TextureDimension::TextureCube, .arrayLayers = 6 }, std::as_bytes(std::span(black)));
	const std::array<glm::vec4, SHCoefficients> zero{};
	m_zeroSH = device.createBuffer({ .size = sizeof(zero), .usage = RHI::BufferUsage::Storage, .debugName = "ZeroSH" }, std::as_bytes(std::span(zero)));
}

SkyRenderer::~SkyRenderer() {
	for (Probe& probe : m_probes)
		destroyProbe(probe);
	for (auto& [key, cached] : m_sets)
		m_device.destroyResourceSet(cached.set);
	for (const RHI::ResourceSetHandle set : m_captureSets)
		m_device.destroyResourceSet(set);
	m_device.destroyResourceSet(m_transmittanceSet);
	m_device.destroyResourceSet(m_multiScatteringSet);
	m_device.destroyResourceSet(m_captureSkyViewSet);
	m_device.destroyTexture(m_captureSkyView);
	m_device.destroyTexture(m_captureCube);
	m_device.destroyTexture(m_transmittance);
	m_device.destroyTexture(m_multiScattering);
	m_device.destroyTexture(m_blackCube);
	m_device.destroyBuffer(m_zeroSH);
	for (uint32_t i = 0; i < 2; ++i) {
		m_device.destroyPipeline(m_backgroundPipelines[i]);
		m_device.destroyShader(m_backgroundShaders[i]);
	}
	for (const RHI::ComputePipelineHandle pipeline : { m_transmittancePipeline, m_multiScatteringPipeline, m_skyViewPipeline, m_capturePipeline,
		m_captureTexturePipeline, m_specularFilterPipeline, m_diffuseSHPipeline })
		m_device.destroyPipeline(pipeline);
	for (const RHI::ShaderHandle shader : { m_transmittanceShader, m_multiScatteringShader, m_skyViewShader, m_captureShader, m_captureTextureShader,
		m_specularFilterShader, m_diffuseSHShader })
		m_device.destroyShader(shader);
	m_device.destroySampler(m_linearClamp);
	m_device.destroySampler(m_equirectSampler);
}

bool SkyRenderer::matches(const ProbeKey& a, const ProbeKey& b) {
	if (a.mode != b.mode || a.texture != b.texture || a.haze != b.haze || a.rotation != b.rotation || a.intensity != b.intensity)
		return false;
	if (glm::dot(a.sunDirection, b.sunDirection) < ProbeSunCos)
		return false;
	for (int i = 0; i < 3; ++i) {
		if (std::abs(a.sunRadiance[i] - b.sunRadiance[i]) > ProbeRadianceTolerance * std::max(a.sunRadiance[i], b.sunRadiance[i]))
			return false;
	}
	return true;
}

SkyRenderer::Probe& SkyRenderer::acquireProbe(const ProbeKey& key) {
	// Yer yoksa en uzun süredir kullanılmayanın yerine.
	Probe* probe = nullptr;
	if (m_probes.size() < MaxProbes) {
		probe = &m_probes.emplace_back();
		probe->specular = m_device.createTexture({ .width = CaptureSize, .height = CaptureSize, .mipLevels = SpecularMips,
			.format = RHI::Format::R16G16B16A16_Float, .usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::Storage,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "EnvironmentSpecular",
			.dimension = RHI::TextureDimension::TextureCube, .arrayLayers = 6 });
		probe->diffuseSH = m_device.createBuffer({ .size = SHCoefficients * sizeof(glm::vec4), .usage = RHI::BufferUsage::Storage,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "EnvironmentSH" });
		for (uint32_t mip = 0; mip < SpecularMips; ++mip) {
			probe->filterSets[mip] = m_device.createResourceSet({
				.textures = { { .binding = 0, .texture = m_captureCube } },
				.samplers = { { .binding = 0, .sampler = m_linearClamp } },
				.debugName = "EnvironmentLighting",
				.storageBuffers = { { .binding = 1, .buffer = probe->diffuseSH } },
				.storageTextures = { { .binding = 0, .texture = probe->specular, .mipLevel = mip } },
			});
		}
	}
	else {
		probe = &*std::min_element(m_probes.begin(), m_probes.end(), [](const Probe& a, const Probe& b) { return a.lastUsedFrame < b.lastUsedFrame; });
	}
	probe->key = key;
	probe->valid = false;
	return *probe;
}

void SkyRenderer::destroyProbe(Probe& probe) {
	for (const RHI::ResourceSetHandle set : probe.filterSets)
		m_device.destroyResourceSet(set);
	m_device.destroyTexture(probe.specular);
	m_device.destroyBuffer(probe.diffuseSH);
}

void SkyRenderer::releaseUnused() {
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_probes, [&](Probe& probe) {
		const bool unused = frame > probe.lastUsedFrame + ProbeReleaseFrames;
		if (unused)
			destroyProbe(probe);
		return unused;
	});
	std::erase_if(m_sets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});
}

RHI::ResourceSetHandle SkyRenderer::getSet(SetKind kind, RHI::TextureHandle texture, uint32_t mip) {
	const SetKey key{ handleKey(texture), mip, kind };
	auto it = m_sets.find(key);
	if (it == m_sets.end()) {
		RHI::ResourceSetDesc desc;
		switch (kind) {
		case SetKind::SkyView:
			desc.textures = { { .binding = 0, .texture = m_transmittance }, { .binding = 1, .texture = m_multiScattering } };
			desc.samplers = { { .binding = 0, .sampler = m_linearClamp } };
			desc.storageTextures = { { .binding = 0, .texture = texture } };
			desc.debugName = "SkyView";
			break;
		case SetKind::CaptureTexture:
			desc.textures = { { .binding = 2, .texture = texture } };
			desc.samplers = { { .binding = 1, .sampler = m_equirectSampler } };
			desc.storageTextures = { { .binding = 1, .texture = m_captureCube, .mipLevel = mip } };
			desc.debugName = "SkyCapture.Texture";
			break;
		case SetKind::BackgroundAtmosphere:
			desc.textures = { { .binding = 0, .texture = texture } };
			desc.samplers = { { .binding = 0, .sampler = m_linearClamp } };
			desc.debugName = "Sky";
			break;
		case SetKind::BackgroundTexture:
			desc.textures = { { .binding = 1, .texture = texture } };
			desc.samplers = { { .binding = 1, .sampler = m_equirectSampler } };
			desc.debugName = "Sky";
			break;
		}
		it = m_sets.emplace(key, CachedSet{ m_device.createResourceSet(desc), 0 }).first;
	}
	it->second.lastUsedFrame = m_device.getFrameNumber();
	return it->second.set;
}

SkyRenderer::ViewSky SkyRenderer::addPasses(RenderGraph& graph, const Environment& environment, const Sun& sun, float altitudeKm, bool drawBackground) {
	CATALYST_PROFILE_FUNCTION();
	if (m_frame != m_device.getFrameNumber()) {
		m_frame = m_device.getFrameNumber();
		releaseUnused();
	}
	// Cihaz yeniden kurulduysa GPU'da üretilen her şey yeniden.
	if (m_backendGeneration != m_device.getBackendGeneration()) {
		m_backendGeneration = m_device.getBackendGeneration();
		m_lutHaze = -1.0f;
		for (Probe& probe : m_probes)
			probe.valid = false;
	}

	ViewSky sky;
	sky.specular = m_blackCube;
	sky.diffuseSH = m_zeroSH;
	const auto importLighting = [&] {
		sky.specularTexture = graph.importTexture("EnvironmentSpecular", sky.specular, *m_device.getTextureDesc(sky.specular));
		sky.diffuseBuffer = graph.importBuffer("EnvironmentSH", sky.diffuseSH, SHCoefficients * sizeof(glm::vec4));
	};
	const float intensity = std::max(environment.skyIntensity, 0.0f);
	ProbeKey key;
	key.mode = static_cast<uint32_t>(environment.sky);
	key.intensity = intensity;

	AtmospherePush push{};
	RGTexture transmittance, multiScattering;
	const TextureAsset* panorama = nullptr;
	if (environment.sky == SkyMode::Atmosphere) {
		const float haze = std::clamp(environment.atmosphereHaze, 0.0f, 10.0f);
		push.atmosphere = AtmosphereParams::earth(haze);
		transmittance = graph.importTexture("Transmittance", m_transmittance, *m_device.getTextureDesc(m_transmittance));
		multiScattering = graph.importTexture("MultiScattering", m_multiScattering, *m_device.getTextureDesc(m_multiScattering));
		sky.transmittance = transmittance;
		sky.multiScattering = multiScattering;
		if (m_lutHaze != haze) {
			m_lutHaze = haze;
			graph.addPass("Transmittance", RGPassType::Compute).storageWrite(transmittance).sideEffect()
				.execute([this, push](RGContext& context) {
					context.commandList.setComputePipeline(m_transmittancePipeline);
					context.commandList.bindResourceSet(0, m_transmittanceSet);
					context.commandList.pushConstants(push);
					context.commandList.dispatch(groups(TransmittanceWidth), groups(TransmittanceHeight));
				});
			graph.addPass("MultiScattering", RGPassType::Compute).sample(transmittance).storageWrite(multiScattering).sideEffect()
				.execute([this, push](RGContext& context) {
					context.commandList.setComputePipeline(m_multiScatteringPipeline);
					context.commandList.bindResourceSet(0, m_multiScatteringSet);
					context.commandList.pushConstants(push);
					context.commandList.dispatch(MultiScatteringSize, MultiScatteringSize);	// texel başına bir grup
				});
		}
		key.haze = haze;
		key.sunDirection = sun.direction;
		key.sunRadiance = sun.radiance;
		push.sunDirection = glm::vec4(sun.direction, 0.0f);	// ışık yer seviyesinden (w: yükseklik 0)
		push.sunIlluminance = glm::vec4(Pi * sun.radiance * intensity, 0.0f);

		if (drawBackground) {
			AtmospherePush viewPush = push;
			viewPush.sunDirection = glm::vec4(sun.direction, std::max(altitudeKm, 0.0f));
			sky.skyView = graph.createTexture({ .name = "SkyView", .width = SkyViewWidth, .height = SkyViewHeight, .format = RHI::Format::R16G16B16A16_Float });
			graph.addPass("SkyView", RGPassType::Compute).sample(transmittance).sample(multiScattering).storageWrite(sky.skyView)
				.execute([this, viewPush, skyView = sky.skyView](RGContext& context) {
					context.commandList.setComputePipeline(m_skyViewPipeline);
					context.commandList.bindResourceSet(0, getSet(SetKind::SkyView, context.getTexture(skyView)));
					context.commandList.pushConstants(viewPush);
					context.commandList.dispatch(groups(SkyViewWidth), groups(SkyViewHeight));
				});
			sky.background = true;
		}
	}
	else if (environment.sky == SkyMode::Texture) {
		panorama = environment.skyTexture.getID().isValid() ? m_assets.getTexture(environment.skyTexture.getID()) : nullptr;
		if (!panorama || !panorama->texture.isValid() || !m_device.getTextureDesc(panorama->texture)) {
			// Seçilmemiş ya da yükleniyor: arka plan kameranın rengi, ışık yok.
			importLighting();
			return sky;
		}
		sky.equirect = graph.importTexture("SkyTexture", panorama->texture, *m_device.getTextureDesc(panorama->texture));
		sky.equirectWidth = panorama->width;
		sky.background = drawBackground;
		key.texture = handleKey(panorama->texture);
		key.rotation = environment.skyRotation;
		push.sunIlluminance = glm::vec4(glm::vec3(intensity), 0.0f);
		push.output.y = glm::radians(environment.skyRotation);
	}
	else {
		importLighting();
		return sky;
	}

	// Gökyüzü ışığı: önbellekte aynı gökyüzü yoksa yeniden hesaplanır.
	const auto found = std::find_if(m_probes.begin(), m_probes.end(), [&](const Probe& probe) { return probe.valid && matches(probe.key, key); });
	Probe& probe = found != m_probes.end() ? *found : acquireProbe(key);
	probe.lastUsedFrame = m_device.getFrameNumber();
	sky.specular = probe.specular;
	sky.diffuseSH = probe.diffuseSH;
	sky.environmentLighting = true;
	importLighting();
	if (probe.valid)
		return sky;
	probe.valid = true;

	const RGTexture capture = graph.importTexture("SkyCapture", m_captureCube, *m_device.getTextureDesc(m_captureCube));
	const bool fromTexture = environment.sky == SkyMode::Texture;
	RGTexture captureView;
	if (!fromTexture) {
		// Atmosfer: önce yer seviyesinden görülen gökyüzü (küp ondan ucuzca doldurulur; arka planla aynı model).
		captureView = graph.importTexture("SkyCaptureView", m_captureSkyView, *m_device.getTextureDesc(m_captureSkyView));
		graph.addPass("SkyCaptureView", RGPassType::Compute).sample(transmittance).sample(multiScattering).storageWrite(captureView).sideEffect()
			.execute([this, push](RGContext& context) {
				context.commandList.setComputePipeline(m_skyViewPipeline);
				context.commandList.bindResourceSet(0, m_captureSkyViewSet);
				context.commandList.pushConstants(push);
				context.commandList.dispatch(groups(SkyViewWidth), groups(SkyViewHeight));
			});
	}
	auto capturePass = graph.addPass("SkyCapture", RGPassType::Compute);
	capturePass.storageWrite(capture).sideEffect();
	if (fromTexture)
		capturePass.sample(sky.equirect);
	else
		capturePass.sample(captureView);
	const uint32_t panoramaWidth = sky.equirectWidth;
	capturePass.execute([this, push, fromTexture, equirect = sky.equirect, panoramaWidth](RGContext& context) {
		context.commandList.setComputePipeline(fromTexture ? m_captureTexturePipeline : m_capturePipeline);
		// Her mip ayrı hesaplanır (gökyüzü düzgün: aşağı örneklemeye gerek yok). Panoramada mip'in açısal çözünürlüğüne
		// uygun mip'inden okunur.
		for (uint32_t mip = 0; mip < m_captureMips; ++mip) {
			const uint32_t size = RHI::mipSize(CaptureSize, mip);
			AtmospherePush mipPush = push;
			mipPush.output.x = static_cast<float>(size);
			if (fromTexture) {
				mipPush.output.z = std::max(std::log2(static_cast<float>(panoramaWidth) / (4.0f * static_cast<float>(size))), 0.0f);
				context.commandList.bindResourceSet(0, getSet(SetKind::CaptureTexture, context.getTexture(equirect), mip));
			}
			else {
				context.commandList.bindResourceSet(0, m_captureSets[mip]);
			}
			context.commandList.pushConstants(mipPush);
			context.commandList.dispatch(groups(size), groups(size), 6);
		}
	});

	const RGTexture specular = sky.specularTexture;
	// Atmosferin gökyüzü pürüzsüz (güneş diski küpte yok): daha az örnek yeterli. Panoramada parlak küçük kaynaklar olabilir.
	const uint32_t samples = fromTexture ? SpecularSamples : SpecularSamples / 2;
	graph.addPass("SpecularFilter", RGPassType::Compute).sample(capture).storageWrite(specular).sideEffect()
		.execute([this, &probe, samples](RGContext& context) {
			context.commandList.setComputePipeline(m_specularFilterPipeline);
			for (uint32_t mip = 0; mip < SpecularMips; ++mip) {
				const uint32_t size = RHI::mipSize(CaptureSize, mip);
				const FilterPush filter{ size, CaptureSize, static_cast<float>(mip) / static_cast<float>(SpecularMips - 1), mip == 0 ? 1u : samples,
					0.0f, 0, {} };
				context.commandList.bindResourceSet(0, probe.filterSets[mip]);
				context.commandList.pushConstants(filter);
				context.commandList.dispatch(groups(size), groups(size), 6);
			}
		});
	graph.addPass("DiffuseSH", RGPassType::Compute).sample(capture).storageWrite(sky.diffuseBuffer).sideEffect()
		.execute([this, &probe](RGContext& context) {
			const FilterPush filter{ 0, CaptureSize, 0.0f, 0, static_cast<float>(SHSourceMip), RHI::mipSize(CaptureSize, SHSourceMip), {} };
			context.commandList.setComputePipeline(m_diffuseSHPipeline);
			context.commandList.bindResourceSet(0, probe.filterSets[0]);
			context.commandList.pushConstants(filter);
			context.commandList.dispatch(1);
		});
	return sky;
}

void SkyRenderer::addBackgroundPass(RenderGraph& graph, const ViewSky& sky, RGTexture color, RGTexture depth, RHI::ResourceSetHandle frameSet) {
	if (!sky.background)
		return;
	const bool texture = sky.equirect.isValid();
	const RGTexture source = texture ? sky.equirect : sky.skyView;
	graph.addPass("Sky").color(color, RHI::LoadOp::Load).depthRead(depth).sample(source)
		.execute([this, texture, source, frameSet](RGContext& context) {
			context.commandList.setPipeline(m_backgroundPipelines[texture ? 1 : 0]);
			context.commandList.bindResourceSet(0, frameSet);
			context.commandList.bindResourceSet(1, getSet(texture ? SetKind::BackgroundTexture : SetKind::BackgroundAtmosphere, context.getTexture(source)));
			context.commandList.draw(3);
		});
}
