#include "Renderer/SceneRenderer.h"
#include "Animation/AnimationSystem.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetTypes.h"
#include "Catalyst/Scene/Scene.h"
#include "Math/MathInterop.h"
#include "Renderer/DebugDraw.h"
#include "Renderer/Image.h"
#include "Renderer/GpuMesh.h"
#include "Renderer/RenderTarget.h"
#include "Renderer/RenderView.h"
#include "Renderer/TextureLoader.h"
#include "Core/Assert.h"
#include "Core/Log/EngineLog.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Profiler.h"
#include "GameUI/UIRenderer.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>

using namespace Catalyst;

namespace {
	glm::vec3 linearColor(const Color& color) {
		const Color linear = color.toLinear();
		return { linear.r, linear.g, linear.b };
	}
	uint64_t handleKey(RHI::TextureHandle texture) {
		return (static_cast<uint64_t>(texture.generation) << 32) | texture.index;
	}
	uint64_t handleKey(RHI::ShaderHandle shader) {
		return (static_cast<uint64_t>(shader.generation) << 32) | shader.index;
	}
	uint64_t skinKey(const Scene& scene, uint32_t entity) {
		// Sahnenin adresi ile entity: aynı frame'de aynı nesne iki görünümde çizilirse eklemleri bir kez yüklenir.
		return (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&scene)) * 0x9E3779B97F4A7C15ull) ^ entity;
	}
	const glm::mat4 Identity{ 1.0f };

	// viewProjection'ın görüş hacmi (derinlik 0..1): ax + by + cz + d >= 0 içeride.
	struct Frustum {
		glm::vec4 planes[6];

		explicit Frustum(const glm::mat4& m) {
			const glm::vec4 row0(m[0][0], m[1][0], m[2][0], m[3][0]);
			const glm::vec4 row1(m[0][1], m[1][1], m[2][1], m[3][1]);
			const glm::vec4 row2(m[0][2], m[1][2], m[2][2], m[3][2]);
			const glm::vec4 row3(m[0][3], m[1][3], m[2][3], m[3][3]);
			planes[0] = row3 + row0;	// sol
			planes[1] = row3 - row0;	// sağ
			planes[2] = row3 + row1;	// alt
			planes[3] = row3 - row1;	// üst
			planes[4] = row2;			// yakın (z >= 0)
			planes[5] = row3 - row2;	// uzak (z <= w)
		}

		bool intersects(const AABB& box) const {
			for (const glm::vec4& plane : planes) {
				// Kutunun düzlemin normali yönündeki en uzak köşesi bile dışarıdaysa kutu tamamen dışarıda.
				const glm::vec3 positive(plane.x >= 0.0f ? box.max.x : box.min.x, plane.y >= 0.0f ? box.max.y : box.min.y,
					plane.z >= 0.0f ? box.max.z : box.min.z);
				if (glm::dot(glm::vec3(plane), positive) + plane.w < 0.0f)
					return false;
			}
			return true;
		}
	};

	// Sıralama anahtarı: [63] saydam, opaklarda [62..61] pipeline (çift taraflı, skin) + [32..60] materyal + [0..31] uzaklık
	// (önden arkaya); saydamlarda [31..62] ters uzaklık (arkadan öne). Pozitif float'ların bit deseni sırayı korur.
	uint64_t makeSortKey(bool transparent, bool doubleSided, bool skinned, uint32_t material, float distance) {
		const uint32_t depth = std::bit_cast<uint32_t>(std::max(distance, 0.0f));
		if (transparent) {
			const uint32_t inverted = ~depth;
			return (1ull << 63) | (static_cast<uint64_t>(inverted) << 31) | (doubleSided ? 1ull << 30 : 0ull) | (skinned ? 1ull << 29 : 0ull);
		}
		return (doubleSided ? 1ull << 62 : 0ull) | (skinned ? 1ull << 61 : 0ull) | (static_cast<uint64_t>(material & 0x1FFFFFFFu) << 32) | depth;
	}
}

SceneRenderer::SceneRenderer(RHI::Device& device, AssetManager& assets) : m_device(device), m_assets(assets) {
	CATALYST_PROFILE_FUNCTION();
	m_ui = std::make_unique<UIRenderer>(device, assets);
	m_compositeSampler = device.createSampler({
		.mipFilter = RHI::Filter::Nearest,
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "Composite",
	});

	for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view) {
			m_frameBuffers[frame][view] = device.createBuffer({
				.size = sizeof(FrameUniforms),
				.usage = RHI::BufferUsage::Uniform,
				.memory = RHI::MemoryType::Upload,
				.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("SceneFrame[{}][{}]", frame, view),
			});
			m_frameSets[frame][view] = device.createResourceSet({
				.buffers = { { .binding = 0, .buffer = m_frameBuffers[frame][view] } },
				.debugName = "SceneFrame",
			});
		}
	}
	createPipelines();
}

SceneRenderer::~SceneRenderer() {
	for (auto& [key, skin] : m_skins) {
		for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
			m_device.destroyResourceSet(skin.sets[frame]);
			m_device.destroyBuffer(skin.buffers[frame]);
		}
	}
	for (auto& [key, shader] : m_skinnedShaders)
		m_device.destroyShader(shader);
	for (auto& [key, cached] : m_compositeSets)
		m_device.destroyResourceSet(cached.set);
	for (auto& [format, pipeline] : m_compositePipelines)
		m_device.destroyPipeline(pipeline);
	for (auto& [key, pipeline] : m_materialPipelines)
		m_device.destroyPipeline(pipeline);
	m_device.destroyPipeline(m_debugPipeline);
	for (const RHI::PipelineHandle pipeline : m_entityIdPipelines)
		m_device.destroyPipeline(pipeline);
	for (const RHI::PipelineHandle pipeline : m_entityIdSkinnedPipelines)
		m_device.destroyPipeline(pipeline);
	m_device.destroyShader(m_entityIdShader);
	m_device.destroyShader(m_entityIdSkinnedShader);
	for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
		m_device.destroyBuffer(m_debugVertexBuffers[frame]);
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view) {
			m_device.destroyResourceSet(m_frameSets[frame][view]);
			m_device.destroyBuffer(m_frameBuffers[frame][view]);
		}
	}
	m_device.destroyShader(m_debugShader);
	m_device.destroyShader(m_compositeShader);
	m_device.destroySampler(m_compositeSampler);
}

void SceneRenderer::createPipelines() {
	m_debugShader = m_device.createShader({ .path = "engine://shaders/DebugLines.hlsl", .debugName = "DebugLines" });
	m_compositeShader = m_device.createShader({ .path = "engine://shaders/Composite.hlsl", .debugName = "Composite" });

	RHI::GraphicsPipelineDesc debug;
	debug.shader = m_debugShader;
	debug.vertexLayouts = { RHI::VertexLayout{
		{ RHI::ShaderDataType::Float3, "POSITION" },
		{ RHI::ShaderDataType::UByte4Norm, "COLOR0" },
	} };
	debug.topology = RHI::PrimitiveTopology::LineList;
	debug.rasterizer.cullMode = RHI::CullMode::None;
	debug.depthStencil = { .depthTest = true, .depthWrite = false, .depthCompare = RHI::CompareOp::LessOrEqual };
	debug.blend = { .enabled = true };
	debug.colorFormats = { ColorFormat };
	debug.depthFormat = DepthFormat;
	debug.debugName = "DebugLines";
	m_debugPipeline = m_device.createGraphicsPipeline(debug);

	m_entityIdShader = m_device.createShader({ .path = "engine://shaders/EntityId.hlsl", .debugName = "EntityId" });
	m_entityIdSkinnedShader = m_device.createShader({ .path = "engine://shaders/EntityId.hlsl", .vertexEntry = "VSSkinned", .debugName = "EntityId.Skinned" });
	for (uint32_t i = 0; i < 2; ++i) {
		RHI::GraphicsPipelineDesc ids;
		ids.shader = m_entityIdShader;
		ids.vertexLayouts = { GpuMesh::getVertexLayout() };
		ids.rasterizer.cullMode = i == 0 ? RHI::CullMode::Back : RHI::CullMode::None;
		ids.colorFormats = { EntityIdFormat };
		ids.depthFormat = DepthFormat;
		ids.debugName = i == 0 ? "EntityId" : "EntityId.DoubleSided";
		m_entityIdPipelines[i] = m_device.createGraphicsPipeline(ids);
		ids.shader = m_entityIdSkinnedShader;
		ids.vertexLayouts = { GpuMesh::getVertexLayout(), GpuMesh::getSkinVertexLayout() };
		ids.debugName = i == 0 ? "EntityId.Skinned" : "EntityId.Skinned.DoubleSided";
		m_entityIdSkinnedPipelines[i] = m_device.createGraphicsPipeline(ids);
	}
}

RHI::ShaderHandle SceneRenderer::getSkinnedShader(RHI::ShaderHandle shader) {
	const uint64_t key = handleKey(shader);
	if (const auto it = m_skinnedShaders.find(key); it != m_skinnedShaders.end())
		return it->second;
	const RHI::ShaderDesc* desc = m_device.getShaderDesc(shader);
	if (!desc)
		return {};
	// Kendi yazılmış bir shader VSSkinned içermiyorsa skin'li mesh'ler varsayılan Lit shader'ıyla çizilir (bir kez uyarı).
	bool hasEntry = false;
	{
		std::ifstream file(FileSystem::resolve(desc->path), std::ios::binary);
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		hasEntry = text.find("VSSkinned") != std::string::npos;
	}
	RHI::ShaderHandle variant;
	if (hasEntry) {
		RHI::ShaderDesc skinned = *desc;
		skinned.vertexEntry = "VSSkinned";
		skinned.debugName = desc->debugName + ".Skinned";
		variant = m_device.createShader(skinned);
	}
	else {
		CATALYST_CORE_WARN("'{0}' shader'ında VSSkinned yok: skin'li mesh'ler varsayılan shader'la çiziliyor (bkz. engine://shaders/Lit.hlsl).", desc->path);
		const RHI::ShaderHandle lit = m_assets.getShader(BuiltinAssets::LitShader);
		if (lit.isValid() && handleKey(lit) != key)
			return getSkinnedShader(lit);
	}
	m_skinnedShaders.emplace(key, variant);
	return variant;
}

RHI::PipelineHandle SceneRenderer::getMaterialPipeline(RHI::ShaderHandle shader, bool doubleSided, bool wireframe, bool skinned) {
	const uint64_t key = (((static_cast<uint64_t>(shader.generation) << 32) | shader.index) << 3) | (skinned ? 4u : 0u) | (doubleSided ? 2u : 0u)
		| (wireframe ? 1u : 0u);
	if (const auto it = m_materialPipelines.find(key); it != m_materialPipelines.end())
		return it->second;
	// Materyal shader'ları sahne sözleşmesine uyar: standart vertex formatı, set 0 frame verisi, push constant'ta nesne.
	// Skin'li varyant: VSSkinned, ikinci vertex buffer'da eklemler, set 2'de eklem matrisleri.
	RHI::GraphicsPipelineDesc desc;
	desc.shader = skinned ? getSkinnedShader(shader) : shader;
	desc.vertexLayouts = { GpuMesh::getVertexLayout() };
	if (skinned)
		desc.vertexLayouts.push_back(GpuMesh::getSkinVertexLayout());
	desc.rasterizer.cullMode = doubleSided ? RHI::CullMode::None : RHI::CullMode::Back;
	desc.rasterizer.polygonMode = wireframe ? RHI::PolygonMode::Line : RHI::PolygonMode::Fill;
	desc.colorFormats = { ColorFormat };
	desc.depthFormat = DepthFormat;
	desc.debugName = std::format("Material{}{}{}", skinned ? ".Skinned" : "", doubleSided ? ".DoubleSided" : "", wireframe ? ".Wireframe" : "");
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_materialPipelines.emplace(key, pipeline);
	return pipeline;
}

void SceneRenderer::renderEntityIds(RHI::CommandList& commandList, Scene& scene, const RenderView& view) {
	CATALYST_PROFILE_FUNCTION();
	if (!view.target || !view.target->isValid())
		return;
	if (m_viewFrame != m_device.getFrameNumber()) {
		m_viewFrame = m_device.getFrameNumber();
		m_viewIndex = 0;
	}
	if (m_viewIndex >= MaxViewsPerFrame) {
		CATALYST_CORE_ERROR("SceneRenderer: frame başına en fazla {0} görünüm çizilebilir (kimlik geçişi atlandı).", MaxViewsPerFrame);
		return;
	}
	// Görünümün istatistikleri (son çizilen görünümün) bu geçişten etkilenmesin.
	const SceneRenderStats stats = m_stats;
	SceneHost::updateTransforms(scene);
	extractDrawItems(scene, view);
	m_stats = stats;

	FrameUniforms uniforms{};
	uniforms.viewProjection = view.getViewProjection();
	const uint32_t slot = m_device.getFrameIndex();
	m_device.updateBuffer(m_frameBuffers[slot][m_viewIndex], uniforms);

	struct ObjectId {
		glm::mat4 model;
		uint32_t id;
		uint32_t padding[3];
	};
	commandList.beginLabel("EntityIds");
	commandList.beginRendering(view.target->makeRenderingInfo({ 0.0f, 0.0f, 0.0f, 0.0f }));
	commandList.bindResourceSet(0, m_frameSets[slot][m_viewIndex]);
	RHI::PipelineHandle boundPipeline;
	RHI::ResourceSetHandle boundSkin;
	const GpuMesh* boundMesh = nullptr;
	for (const DrawItem& item : m_drawItems) {
		const bool skinned = item.skin.isValid();
		const RHI::PipelineHandle pipeline = (skinned ? m_entityIdSkinnedPipelines : m_entityIdPipelines)[item.material->isDoubleSided() ? 1 : 0];
		if (pipeline != boundPipeline) {
			commandList.setPipeline(pipeline);
			boundPipeline = pipeline;
		}
		if (item.mesh != boundMesh) {
			commandList.setVertexBuffer(0, item.mesh->vertexBuffer);
			if (item.mesh->skinBuffer.isValid())
				commandList.setVertexBuffer(1, item.mesh->skinBuffer);
			commandList.setIndexBuffer(item.mesh->indexBuffer, item.mesh->indexType);
			boundMesh = item.mesh;
		}
		if (skinned && item.skin != boundSkin) {
			commandList.bindResourceSet(2, item.skin);
			boundSkin = item.skin;
		}
		commandList.pushConstants(ObjectId{ *item.world, item.entity + 1, {} });
		commandList.drawIndexed(item.submesh->indexCount, 1, item.submesh->firstIndex, 0);
	}
	commandList.endRendering();
	commandList.endLabel();
	++m_viewIndex;
}

RHI::PipelineHandle SceneRenderer::getCompositePipeline(RHI::Format format) {
	if (auto it = m_compositePipelines.find(format); it != m_compositePipelines.end())
		return it->second;
	RHI::GraphicsPipelineDesc desc;
	desc.shader = m_compositeShader;
	desc.rasterizer.cullMode = RHI::CullMode::None;
	desc.depthStencil = { .depthTest = false, .depthWrite = false };
	desc.colorFormats = { format };
	desc.debugName = "Composite";
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_compositePipelines.emplace(format, pipeline);
	return pipeline;
}

RHI::ResourceSetHandle SceneRenderer::getCompositeResourceSet(RHI::TextureHandle source) {
	const uint64_t frame = m_device.getFrameNumber();
	// Kullanılmayanlar (ör. boyutlanınca silinen eski render target'ların set'leri) temizlenir.
	std::erase_if(m_compositeSets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});

	auto it = m_compositeSets.find(handleKey(source));
	if (it == m_compositeSets.end()) {
		const RHI::ResourceSetHandle set = m_device.createResourceSet({
			.textures = { { .binding = 0, .texture = source } },
			.samplers = { { .binding = 0, .sampler = m_compositeSampler } },
			.debugName = "Composite",
		});
		it = m_compositeSets.emplace(handleKey(source), CachedSet{ set, frame }).first;
	}
	it->second.lastUsedFrame = frame;
	return it->second.set;
}

void SceneRenderer::extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms) {
	const entt::registry& registry = SceneHost::getRegistry(scene);
	uniforms.lightDirection = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
	uniforms.lightColor = glm::vec4(0.0f);
	uniforms.lightCount = glm::uvec4(0);

	struct Candidate {
		float distanceSquared;
		LocalLightData data;
	};
	std::vector<Candidate> locals;
	bool hasDirectional = false;
	uint32_t lightCount = 0;
	for (const auto [entity, light, world] : registry.view<const Light, const WorldTransformComponent>().each()) {
		if (!world.activeInHierarchy || light.intensity <= 0.0f)
			continue;
		++lightCount;
		const glm::vec3 radiance = linearColor(light.color) * light.intensity;
		// Işık transform.forward() (-Z) yönüne gider.
		const glm::vec3 forward = -glm::vec3(world.world[2]);
		const glm::vec3 direction = glm::dot(forward, forward) > 1.0e-12f ? glm::normalize(forward) : glm::vec3(0.0f, -1.0f, 0.0f);
		if (light.type == LightType::Directional) {
			// Sahnenin "güneşi": ilk aktif directional ışık (Faz 10'da birden fazla + gölgeler).
			if (!hasDirectional) {
				hasDirectional = true;
				uniforms.lightDirection = glm::vec4(direction, 0.0f);
				uniforms.lightColor = glm::vec4(radiance, 1.0f);
			}
			continue;
		}
		const glm::vec3 position(world.world[3]);
		const float halfAngle = glm::radians(std::clamp(light.spotAngle, 1.0f, 179.0f) * 0.5f);
		LocalLightData data;
		data.position = glm::vec4(position, std::max(light.range, 1.0e-3f));
		data.color = glm::vec4(radiance, light.type == LightType::Spot ? 1.0f : 0.0f);
		data.direction = glm::vec4(direction, std::cos(halfAngle));
		data.parameters = glm::vec4(std::cos(halfAngle * 0.75f), 0.0f, 0.0f, 0.0f);
		const glm::vec3 offset = position - view.cameraPosition;
		locals.push_back({ glm::dot(offset, offset), data });
	}
	// Sınırdan fazlaysa kameraya en yakınlar.
	if (locals.size() > MaxLocalLights) {
		std::partial_sort(locals.begin(), locals.begin() + MaxLocalLights, locals.end(),
			[](const Candidate& a, const Candidate& b) { return a.distanceSquared < b.distanceSquared; });
		locals.resize(MaxLocalLights);
	}
	for (size_t i = 0; i < locals.size(); ++i)
		uniforms.lights[i] = locals[i].data;
	uniforms.lightCount.x = static_cast<uint32_t>(locals.size());
	m_stats.lights = lightCount;

	const Environment& environment = scene.getEnvironment();
	uniforms.ambientColor = glm::vec4(linearColor(environment.ambientColor) * environment.ambientIntensity, 1.0f);
}

void SceneRenderer::extractDrawItems(Scene& scene, const RenderView& view) {
	CATALYST_PROFILE_FUNCTION();
	const entt::registry& registry = SceneHost::getRegistry(scene);
	const Frustum frustum(view.getViewProjection());
	m_drawItems.clear();
	const GpuMaterial* defaultMaterial = m_assets.getMaterial(BuiltinAssets::DefaultMaterial);
	for (const auto [entity, renderer, world] : registry.view<const MeshRenderer, const WorldTransformComponent>().each()) {
		if (!renderer.enabled || !world.activeInHierarchy)
			continue;
		const GpuMesh* resolvedMesh = renderer.mesh.getID().isValid() ? m_assets.getMesh(renderer.mesh.getID()) : nullptr;
		if (!resolvedMesh) {
			// Yükleniyor (ya da bulunamadı): hazır olunca çizilir.
			if (renderer.mesh.getID().isValid())
				++m_stats.loading;
			continue;
		}
		++m_stats.renderers;
		const GpuMesh& mesh = *resolvedMesh;
		glm::vec3 center(world.world[3]);
		if (mesh.bounds.isValid()) {
			const AABB bounds = mesh.bounds.transformed(world.world);
			if (m_settings.frustumCulling && !frustum.intersects(bounds)) {
				++m_stats.culled;
				continue;
			}
			center = bounds.getCenter();
		}
		const glm::vec3 offset = center - view.cameraPosition;
		const float distance = std::sqrt(glm::dot(offset, offset));
		for (size_t i = 0; i < mesh.submeshes.size(); ++i) {
			const Material reference = i < renderer.materials.size() ? renderer.materials[i] : (renderer.materials.empty() ? Material() : renderer.materials.front());
			const GpuMaterial* material = reference.getID().isValid() ? m_assets.getMaterial(reference.getID()) : nullptr;
			if (!material || !material->isValid())
				material = defaultMaterial;
			if (!material || !material->isValid())
				continue;
			const RHI::PipelineHandle pipeline = getMaterialPipeline(material->getShader(), material->isDoubleSided(), m_settings.wireframe);
			// Saydamlar (AlphaMode::Blend) şimdilik opak pipeline'la ama opaklardan sonra, arkadan öne çizilir (Faz 10).
			const bool transparent = material->getAlphaMode() == AlphaMode::Blend;
			m_drawItems.push_back({ makeSortKey(transparent, material->isDoubleSided(), false, material->getResourceSet().index, distance), &mesh,
				&mesh.submeshes[i], material, pipeline, &world.world, &world.normalMatrix, static_cast<uint32_t>(entity), {} });
		}
	}

	// Skin'li mesh'ler: köşeler kemiklerin dünya matrisleriyle (nesnenin kendi Transform'u kullanılmaz). Sınırlar eklemlerden.
	for (const auto [entity, renderer, world] : registry.view<const SkinnedMeshRenderer, const WorldTransformComponent>().each()) {
		if (!renderer.enabled || !world.activeInHierarchy)
			continue;
		const GpuMesh* resolvedMesh = renderer.mesh.getID().isValid() ? m_assets.getMesh(renderer.mesh.getID()) : nullptr;
		if (!resolvedMesh) {
			if (renderer.mesh.getID().isValid())
				++m_stats.loading;
			continue;
		}
		++m_stats.renderers;
		const GpuMesh& mesh = *resolvedMesh;
		AABB bounds;
		RHI::ResourceSetHandle skin;
		if (mesh.isSkinned())
			skin = prepareSkin(scene, static_cast<uint32_t>(entity), renderer, *mesh.skin, world.world, bounds, mesh.bounds);
		else if (mesh.bounds.isValid())
			bounds = mesh.bounds.transformed(world.world);	// skin'siz mesh: MeshRenderer gibi
		glm::vec3 center(world.world[3]);
		if (bounds.isValid()) {
			if (m_settings.frustumCulling && !frustum.intersects(bounds)) {
				++m_stats.culled;
				continue;
			}
			center = bounds.getCenter();
		}
		const glm::vec3 offset = center - view.cameraPosition;
		const float distance = std::sqrt(glm::dot(offset, offset));
		const bool skinned = skin.isValid();
		for (size_t i = 0; i < mesh.submeshes.size(); ++i) {
			const Material reference = i < renderer.materials.size() ? renderer.materials[i] : (renderer.materials.empty() ? Material() : renderer.materials.front());
			const GpuMaterial* material = reference.getID().isValid() ? m_assets.getMaterial(reference.getID()) : nullptr;
			if (!material || !material->isValid())
				material = defaultMaterial;
			if (!material || !material->isValid())
				continue;
			const RHI::PipelineHandle pipeline = getMaterialPipeline(material->getShader(), material->isDoubleSided(), m_settings.wireframe, skinned);
			const bool transparent = material->getAlphaMode() == AlphaMode::Blend;
			m_drawItems.push_back({ makeSortKey(transparent, material->isDoubleSided(), skinned, material->getResourceSet().index, distance), &mesh,
				&mesh.submeshes[i], material, pipeline, skinned ? &Identity : &world.world, skinned ? &Identity : &world.normalMatrix,
				static_cast<uint32_t>(entity), skin });
		}
	}
	std::sort(m_drawItems.begin(), m_drawItems.end(), [](const DrawItem& a, const DrawItem& b) { return a.sortKey < b.sortKey; });
	releaseUnusedSkins();
}

RHI::ResourceSetHandle SceneRenderer::prepareSkin(Scene& scene, uint32_t entity, const SkinnedMeshRenderer& renderer, const MeshSkin& skin,
	const glm::mat4& world, AABB& bounds, const AABB& meshBounds) {
	AnimationSystem::computeSkinMatrices(scene, renderer, skin, world, m_skinMatrices);
	const auto count = static_cast<uint32_t>(std::min<size_t>(m_skinMatrices.size(), MaxJoints));
	// Sınırlar: mesh'in (bağlama duruşundaki) kutusu her eklemin matrisiyle; her köşe eklemlerin ağırlıklı ortalaması olduğu
	// için hepsini saran kutunun içindedir.
	if (meshBounds.isValid()) {
		for (uint32_t joint = 0; joint < count; ++joint)
			bounds.expand(meshBounds.transformed(m_skinMatrices[joint]));
	}

	const uint64_t frame = m_device.getFrameNumber();
	const uint32_t slot = m_device.getFrameIndex();
	SkinBuffers& cached = m_skins[skinKey(scene, entity)];
	cached.lastUsedFrame = frame;
	if (!cached.buffers[slot].isValid()) {
		cached.buffers[slot] = m_device.createBuffer({
			.size = MaxJoints * 3 * sizeof(glm::vec4),
			.usage = RHI::BufferUsage::Uniform,
			.memory = RHI::MemoryType::Upload,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
			.debugName = "SkinJoints",
		});
		cached.sets[slot] = m_device.createResourceSet({ .buffers = { { .binding = 0, .buffer = cached.buffers[slot] } }, .debugName = "SkinJoints" });
	}
	// Aynı frame'deki ikinci görünüm (ör. sahne ve oyun görünümü) yeniden yüklemez.
	if (cached.uploadedFrame != frame) {
		m_skinRows.resize(static_cast<size_t>(count) * 3);
		for (uint32_t joint = 0; joint < count; ++joint) {
			const glm::mat4& m = m_skinMatrices[joint];
			for (int row = 0; row < 3; ++row)
				m_skinRows[joint * 3 + static_cast<uint32_t>(row)] = glm::vec4(m[0][row], m[1][row], m[2][row], m[3][row]);
		}
		if (!m_skinRows.empty())
			m_device.updateBuffer(cached.buffers[slot], std::as_bytes(std::span<const glm::vec4>(m_skinRows)));
		cached.uploadedFrame = frame;
	}
	return cached.sets[slot];
}

void SceneRenderer::releaseUnusedSkins() {
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_skins, [&](auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused) {
			for (uint32_t slot = 0; slot < RHI::MaxFramesInFlight; ++slot) {
				m_device.destroyResourceSet(entry.second.sets[slot]);
				m_device.destroyBuffer(entry.second.buffers[slot]);
			}
		}
		return unused;
	});
}

void SceneRenderer::render(RHI::CommandList& commandList, Scene& scene, const RenderView& view) {
	CATALYST_PROFILE_FUNCTION();
	if (!view.target || !view.target->isValid())
		return;
	if (m_viewFrame != m_device.getFrameNumber()) {
		m_viewFrame = m_device.getFrameNumber();
		m_viewIndex = 0;
	}
	if (m_viewIndex >= MaxViewsPerFrame) {
		CATALYST_CORE_ERROR("SceneRenderer: frame başına en fazla {0} görünüm çizilebilir.", MaxViewsPerFrame);
		return;
	}
	const RenderTarget& target = *view.target;
	if (!m_formatWarningShown && (target.getDesc().colorFormat != ColorFormat || target.getDesc().depthFormat != DepthFormat)) {
		CATALYST_CORE_WARN("SceneRenderer: '{0}' hedefinin formatları beklenenden farklı (pipeline'lar R16G16B16A16_Float + D32_Float için).", target.getDesc().name);
		m_formatWarningShown = true;
	}

	// Extract + prepare
	m_stats = {};
	SceneHost::updateTransforms(scene);
	FrameUniforms uniforms{};
	uniforms.viewProjection = view.getViewProjection();
	uniforms.cameraPosition = glm::vec4(view.cameraPosition, 1.0f);
	extractLights(scene, view, uniforms);
	extractDrawItems(scene, view);

	const uint32_t slot = m_device.getFrameIndex();
	m_device.updateBuffer(m_frameBuffers[slot][m_viewIndex], uniforms);

	// Dünyadaki arayüzlerin (WorldSpace canvas) geometrisi pass'ten önce hazırlanır.
	const bool worldUI = m_ui->prepareWorld(scene, glm::vec2(static_cast<float>(target.getWidth()), static_cast<float>(target.getHeight())));

	// Submit
	const glm::vec3 clear = linearColor(view.backgroundColor);
	commandList.beginLabel("Scene");
	commandList.beginRendering(target.makeRenderingInfo({ clear.r, clear.g, clear.b, 1.0f }));
	commandList.bindResourceSet(0, m_frameSets[slot][m_viewIndex]);
	RHI::PipelineHandle boundPipeline;
	RHI::ResourceSetHandle boundMaterial, boundSkin;
	const GpuMesh* boundMesh = nullptr;
	for (const DrawItem& item : m_drawItems) {
		if (item.pipeline != boundPipeline) {
			commandList.setPipeline(item.pipeline);
			boundPipeline = item.pipeline;
		}
		if (item.material->getResourceSet() != boundMaterial) {
			commandList.bindResourceSet(1, item.material->getResourceSet());
			boundMaterial = item.material->getResourceSet();
		}
		if (item.mesh != boundMesh) {
			commandList.setVertexBuffer(0, item.mesh->vertexBuffer);
			if (item.mesh->skinBuffer.isValid())
				commandList.setVertexBuffer(1, item.mesh->skinBuffer);
			commandList.setIndexBuffer(item.mesh->indexBuffer, item.mesh->indexType);
			boundMesh = item.mesh;
		}
		if (item.skin.isValid()) {
			// Skin'li çizim: kemik matrisleri dünya uzayında, nesne verisi (push constant) kullanılmaz.
			if (item.skin != boundSkin) {
				commandList.bindResourceSet(2, item.skin);
				boundSkin = item.skin;
			}
			commandList.drawIndexed(item.submesh->indexCount, 1, item.submesh->firstIndex, 0);
			++m_stats.drawCalls;
			continue;
		}
		commandList.pushConstants(ObjectData{ *item.world, *item.normalMatrix });
		commandList.drawIndexed(item.submesh->indexCount, 1, item.submesh->firstIndex, 0);
		++m_stats.drawCalls;
	}
	if (m_settings.debugDraw && view.debugDraw)
		drawDebugLines(commandList);
	// Saydam yüzey: sahnenin derinliğiyle sınanır, derinlik yazmaz (kendi pipeline'ı ve resource set'leri).
	if (worldUI)
		m_ui->drawWorld(commandList, view.getViewProjection());
	commandList.endRendering();
	commandList.endLabel();
	++m_viewIndex;
}

void SceneRenderer::renderUI(RHI::CommandList& commandList, Scene& scene, RHI::TextureHandle output, glm::vec2 screenSize, const glm::mat3& screenToTarget) {
	m_ui->renderScreen(commandList, scene, output, screenSize, screenToTarget);
}

void SceneRenderer::drawDebugLines(RHI::CommandList& commandList) {
	const std::span<const DebugDraw::LineVertex> vertices = DebugDraw::getVertices();
	if (vertices.empty())
		return;
	CATALYST_PROFILE_FUNCTION();
	const uint32_t slot = m_device.getFrameIndex();
	// Aynı frame'deki ikinci görünüm aynı çizgileri yeniden yüklemez.
	if (m_debugUploadedFrame != m_device.getFrameNumber()) {
		const uint64_t bytes = vertices.size_bytes();
		if (!m_debugVertexBuffers[slot].isValid() || m_debugVertexCapacity[slot] < bytes) {
			m_device.destroyBuffer(m_debugVertexBuffers[slot]);
			m_debugVertexCapacity[slot] = std::max<uint64_t>(bytes + bytes / 2, 64 * 1024);
			m_debugVertexBuffers[slot] = m_device.createBuffer({
				.size = m_debugVertexCapacity[slot],
				.usage = RHI::BufferUsage::Vertex,
				.memory = RHI::MemoryType::Upload,
				.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("DebugLines[{}]", slot),
			});
		}
		m_device.updateBuffer(m_debugVertexBuffers[slot], std::as_bytes(vertices));
		m_debugUploadedFrame = m_device.getFrameNumber();
		m_debugVertexCount = static_cast<uint32_t>(vertices.size());
	}

	RHI::ScopedLabel label(commandList, "DebugDraw");
	commandList.setPipeline(m_debugPipeline);
	commandList.setVertexBuffer(0, m_debugVertexBuffers[slot]);
	commandList.draw(m_debugVertexCount);
}

void SceneRenderer::composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output) {
	CATALYST_PROFILE_FUNCTION();
	if (!m_device.getTextureDesc(source))
		return;
	RHI::Format format = RHI::Format::SwapchainColor;	// API değişince pipeline o anki swapchain formatıyla kurulur
	if (output.isValid()) {
		const RHI::TextureDesc* desc = m_device.getTextureDesc(output);
		if (!desc)
			return;
		format = desc->format;
	}

	RHI::RenderingInfo rendering;
	rendering.colorAttachments = { { .texture = output, .loadOp = RHI::LoadOp::DontCare } };
	RHI::ScopedLabel label(commandList, "Composite");
	commandList.beginRendering(rendering);
	commandList.setPipeline(getCompositePipeline(format));
	commandList.bindResourceSet(0, getCompositeResourceSet(source));
	commandList.pushConstants(m_settings.exposure);
	commandList.draw(3);
	commandList.endRendering();
}
