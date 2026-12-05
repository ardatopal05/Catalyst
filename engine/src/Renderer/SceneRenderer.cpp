#include "Renderer/SceneRenderer.h"
#include "Animation/AnimationSystem.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetTypes.h"
#include "Catalyst/Scene/Scene.h"
#include "Math/MathInterop.h"
#include "Renderer/Atmosphere.h"
#include "Renderer/DebugDraw.h"
#include "Renderer/Frustum.h"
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
	template<typename T>
	uint64_t handleKey(Handle<T> handle) {
		return (static_cast<uint64_t>(handle.generation) << 32) | handle.index;
	}

	// Exposure.hlsl'deki ExposureParams ile aynı düzen.
	struct ExposureParams {
		uint32_t width, height;
		float minLog2, log2Range;
		float lowFraction, highFraction;
		float minEV, maxEV;
		float compensation;
		float brightBlend, darkBlend;
		float targetLog2;
	};
	static_assert(sizeof(ExposureParams) == 48);

	// Composite.hlsl'deki PushData ile aynı düzen.
	struct CompositeParams {
		float exposure;
		uint32_t toneMapping;
		float padding[2];
	};

	// Histogramın aralığı: log2(parlaklık) -10 .. +10 (yaklaşık 0.001 .. 1000).
	constexpr float HistogramMinLog2 = -10.0f;
	constexpr float HistogramLog2Range = 20.0f;
	constexpr uint32_t HistogramBins = 256;
	// Otomatik pozlamanın hedefi: sahnenin ortalama parlaklığı buna çekilir. Işıklar 1 = beyaz ölçeğinde: gün ışığındaki
	// sahneler yaklaşık olduğu gibi kalır, karanlıklar açılır, çok aydınlıklar kısılır.
	constexpr float ExposureTargetLuminance = 0.5f;
	// Ortalamaya katılan parlaklık aralığı: en karanlık %10 ve en parlak %10 atılır (gölgeler, güneş ve gök).
	constexpr float ExposureLowFraction = 0.1f;
	constexpr float ExposureHighFraction = 0.9f;
	constexpr uint32_t BrdfLutSize = 128;	// BrdfLut.hlsl'deki Size
	uint64_t skinKey(const Scene& scene, uint32_t entity) {
		// Sahnenin adresi ile entity: aynı frame'de aynı nesne iki görünümde çizilirse eklemleri bir kez yüklenir.
		return (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&scene)) * 0x9E3779B97F4A7C15ull) ^ entity;
	}
	const glm::mat4 Identity{ 1.0f };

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

SceneRenderer::SceneRenderer(RHI::Device& device, AssetManager& assets) : m_device(device), m_assets(assets), m_pool(device) {
	CATALYST_PROFILE_FUNCTION();
	m_ui = std::make_unique<UIRenderer>(device, assets);
	m_sky = std::make_unique<SkyRenderer>(device, assets, ColorFormat, DepthFormat);
	m_shadows = std::make_unique<ShadowRenderer>(device, assets);
	m_fog = std::make_unique<FogRenderer>(device, ColorFormat);
	m_shadowSampler = device.createSampler({
		.mipFilter = RHI::Filter::Nearest,
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.maxLod = 0.0f,
		.debugName = "ShadowCompare",
		.compareEnabled = true,
		.compareOp = RHI::CompareOp::LessOrEqual,
	});
	// Gölgesiz görünümlerin boş haritaları: içerikleri (derinlik 1) graph'ta, cihaz her kurulunca temizlenir.
	m_defaultCascades = device.createTexture({
		.format = ShadowRenderer::DepthFormat,
		.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::DepthStencilAttachment,
		.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
		.debugName = "DefaultShadowCascades",
		.dimension = RHI::TextureDimension::Texture2DArray,
	});
	m_defaultAtlas = device.createTexture({
		.format = ShadowRenderer::DepthFormat,
		.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::DepthStencilAttachment,
		.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
		.debugName = "DefaultShadowAtlas",
	});
	m_compositeSampler = device.createSampler({
		.mipFilter = RHI::Filter::Nearest,
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "Composite",
	});
	m_brdfLut = device.createTexture({
		.width = BrdfLutSize,
		.height = BrdfLutSize,
		.format = RHI::Format::R16G16_Float,
		.usage = RHI::TextureUsage::Sampled | RHI::TextureUsage::Storage,
		.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
		.debugName = "BrdfLut",
	});
	m_brdfLutSet = device.createResourceSet({ .debugName = "BrdfLut", .storageTextures = { { .binding = 0, .texture = m_brdfLut } } });

	for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view) {
			m_frameBuffers[frame][view] = device.createBuffer({
				.size = sizeof(FrameUniforms),
				.usage = RHI::BufferUsage::Uniform,
				.memory = RHI::MemoryType::Upload,
				.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("SceneFrame[{}][{}]", frame, view),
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
	for (auto& [key, cached] : m_resourceSets)
		m_device.destroyResourceSet(cached.set);
	for (ExposureState& state : m_exposureStates) {
		m_device.destroyBuffer(state.buffer);
		for (const RHI::BufferHandle readback : state.readback)
			m_device.destroyBuffer(readback);
	}
	m_device.destroyBuffer(m_unitExposure);
	m_device.destroyResourceSet(m_brdfLutSet);
	m_device.destroyPipeline(m_brdfLutPipeline);
	m_device.destroyShader(m_brdfLutShader);
	m_device.destroyPipeline(m_histogramPipeline);
	m_device.destroyPipeline(m_adaptPipeline);
	m_device.destroyShader(m_histogramShader);
	m_device.destroyShader(m_adaptShader);
	for (auto& [format, pipeline] : m_compositePipelines)
		m_device.destroyPipeline(pipeline);
	for (auto& [key, pipeline] : m_debugViewPipelines)
		m_device.destroyPipeline(pipeline);
	for (const RHI::ShaderHandle shader : m_debugViewShaders)
		m_device.destroyShader(shader);
	for (uint32_t i = 0; i < 2; ++i) {
		m_device.destroyPipeline(m_normalsPipelines[i]);
		m_device.destroyPipeline(m_normalsSkinnedPipelines[i]);
	}
	m_device.destroyShader(m_normalsShader);
	m_device.destroyShader(m_normalsSkinnedShader);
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
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view)
			m_device.destroyBuffer(m_frameBuffers[frame][view]);
	}
	m_device.destroyTexture(m_brdfLut);
	m_device.destroyTexture(m_defaultCascades);
	m_device.destroyTexture(m_defaultAtlas);
	m_device.destroySampler(m_shadowSampler);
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
	debug.depthStencil = { .depthTest = true, .depthWrite = false, .depthCompare = RHI::CompareOp::GreaterOrEqual };	// reverse-Z
	debug.blend = { .enabled = true };
	debug.colorFormats = { ColorFormat };
	debug.depthFormat = DepthFormat;
	debug.debugName = "DebugLines";
	m_debugPipeline = m_device.createGraphicsPipeline(debug);

	// Materyalden bağımsız mesh pipeline'ları (entity kimlikleri, normaller): [0] arka yüzler kırpılır, [1] iki taraflı.
	const auto meshPipelines = [&](const char* path, const char* name, RHI::Format format, RHI::ShaderHandle& shader, RHI::ShaderHandle& skinnedShader,
		RHI::PipelineHandle (&pipelines)[2], RHI::PipelineHandle (&skinnedPipelines)[2]) {
		shader = m_device.createShader({ .path = path, .debugName = name });
		skinnedShader = m_device.createShader({ .path = path, .vertexEntry = "VSSkinned", .debugName = std::format("{}.Skinned", name) });
		for (uint32_t i = 0; i < 2; ++i) {
			RHI::GraphicsPipelineDesc desc;
			desc.shader = shader;
			desc.vertexLayouts = { GpuMesh::getVertexLayout() };
			desc.rasterizer.cullMode = i == 0 ? RHI::CullMode::Back : RHI::CullMode::None;
			desc.depthStencil.depthCompare = RHI::CompareOp::Greater;	// reverse-Z
			desc.colorFormats = { format };
			desc.depthFormat = DepthFormat;
			desc.debugName = std::format("{}{}", name, i == 0 ? "" : ".DoubleSided");
			pipelines[i] = m_device.createGraphicsPipeline(desc);
			desc.shader = skinnedShader;
			desc.vertexLayouts = { GpuMesh::getVertexLayout(), GpuMesh::getSkinVertexLayout() };
			desc.debugName = std::format("{}.Skinned{}", name, i == 0 ? "" : ".DoubleSided");
			skinnedPipelines[i] = m_device.createGraphicsPipeline(desc);
		}
	};
	meshPipelines("engine://shaders/EntityId.hlsl", "EntityId", EntityIdFormat, m_entityIdShader, m_entityIdSkinnedShader, m_entityIdPipelines,
		m_entityIdSkinnedPipelines);
	meshPipelines("engine://shaders/DebugNormals.hlsl", "DebugNormals", NormalsFormat, m_normalsShader, m_normalsSkinnedShader, m_normalsPipelines,
		m_normalsSkinnedPipelines);

	// Otomatik pozlama
	m_histogramShader = m_device.createShader({ .path = "engine://shaders/Exposure.hlsl", .debugName = "LuminanceHistogram", .computeEntry = "HistogramMain" });
	m_adaptShader = m_device.createShader({ .path = "engine://shaders/Exposure.hlsl", .debugName = "AutoExposure", .computeEntry = "AdaptMain" });
	m_histogramPipeline = m_device.createComputePipeline({ .shader = m_histogramShader, .debugName = "LuminanceHistogram" });
	m_adaptPipeline = m_device.createComputePipeline({ .shader = m_adaptShader, .debugName = "AutoExposure" });
	const glm::vec4 unit(1.0f, 0.0f, 0.0f, 0.0f);
	m_unitExposure = m_device.createBuffer({ .size = sizeof(unit), .usage = RHI::BufferUsage::Storage, .debugName = "UnitExposure" },
		std::as_bytes(std::span(&unit, 1)));

	m_brdfLutShader = m_device.createShader({ .path = "engine://shaders/BrdfLut.hlsl", .debugName = "BrdfLut", .computeEntry = "CSMain" });
	m_brdfLutPipeline = m_device.createComputePipeline({ .shader = m_brdfLutShader, .debugName = "BrdfLut" });

	constexpr const char* debugViewEntries[] = { "PSColor", "PSUNorm", "PSDepth", "PSVolume" };
	for (uint32_t mode = 0; mode < 4; ++mode) {
		m_debugViewShaders[mode] = m_device.createShader({ .path = "engine://shaders/DebugView.hlsl", .fragmentEntry = debugViewEntries[mode],
			.debugName = std::format("DebugView.{}", debugViewEntries[mode] + 2) });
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
	desc.depthStencil.depthCompare = RHI::CompareOp::Greater;	// reverse-Z: yakın 1, uzak 0
	desc.colorFormats = { ColorFormat };
	desc.depthFormat = DepthFormat;
	desc.debugName = std::format("Material{}{}{}", skinned ? ".Skinned" : "", doubleSided ? ".DoubleSided" : "", wireframe ? ".Wireframe" : "");
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_materialPipelines.emplace(key, pipeline);
	return pipeline;
}

bool SceneRenderer::beginView(const char* what) {
	if (m_viewFrame != m_device.getFrameNumber()) {
		m_viewFrame = m_device.getFrameNumber();
		m_viewIndex = 0;
	}
	if (m_viewIndex >= MaxViewsPerFrame) {
		CATALYST_CORE_ERROR("SceneRenderer: frame başına en fazla {0} görünüm çizilebilir ({1} atlandı).", MaxViewsPerFrame, what);
		return false;
	}
	return true;
}

void SceneRenderer::storeGraphReport(const char* name) {
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_viewGraphs, [&](const ViewGraph& graph) { return frame > graph.frame + 300; });
	auto it = std::find_if(m_viewGraphs.begin(), m_viewGraphs.end(), [&](const ViewGraph& graph) { return graph.name == name; });
	if (it == m_viewGraphs.end()) {
		it = m_viewGraphs.emplace(m_viewGraphs.end());
		it->name = name;
	}
	it->frame = frame;
	it->report = m_graph.getReport();	// vektörlerin kapasitesi yeniden kullanılır
}

void SceneRenderer::renderEntityIds(RHI::CommandList& commandList, Scene& scene, const RenderView& view) {
	CATALYST_PROFILE_FUNCTION();
	const RHI::TextureDesc* outputDesc = view.output.isValid() ? m_device.getTextureDesc(view.output) : nullptr;
	if (!outputDesc || view.width == 0 || view.height == 0 || !beginView("kimlik geçişi"))
		return;
	const uint32_t viewIndex = m_viewIndex++;
	// Görünümün istatistikleri (son çizilen görünümün) bu geçişten etkilenmesin.
	const SceneRenderStats stats = m_stats;
	SceneHost::updateTransforms(scene);
	extractDrawItems(scene, view, false);
	m_stats = stats;

	FrameUniforms uniforms{};
	uniforms.viewProjection = view.getGpuViewProjection();
	const uint32_t slot = m_device.getFrameIndex();
	m_device.updateBuffer(m_frameBuffers[slot][viewIndex], uniforms);
	const RHI::ResourceSetHandle frameSet = getResourceSet(SetKind::Frame, m_sky->getDefaultSpecular(), m_frameBuffers[slot][viewIndex],
		m_sky->getDefaultDiffuseSH());

	m_graph.reset("EntityIds");
	const RGTexture ids = m_graph.importTexture("EntityIds", view.output, *outputDesc);
	const RGTexture depth = m_graph.createTexture({ .name = "EntityIdDepth", .width = view.width, .height = view.height, .format = DepthFormat });
	m_graph.addPass("EntityIds").color(ids, RHI::LoadOp::Clear, { 0.0f, 0.0f, 0.0f, 0.0f }).depth(depth, RHI::LoadOp::Clear, 0.0f)
		.execute([this, frameSet](RGContext& context) {
			context.commandList.bindResourceSet(0, frameSet);
			submitDrawItems(context.commandList, 0, m_drawItems.size(), DrawMode::EntityId);
		});
	m_graph.compile();
	m_graph.execute(commandList, m_pool);
	storeGraphReport("EntityIds");
}

void SceneRenderer::submitDrawItems(RHI::CommandList& commandList, size_t begin, size_t end, DrawMode mode) {
	struct ObjectId {
		glm::mat4 model;
		uint32_t id;
		uint32_t padding[3];
	};
	RHI::PipelineHandle boundPipeline;
	RHI::ResourceSetHandle boundMaterial, boundSkin;
	const GpuMesh* boundMesh = nullptr;
	for (size_t i = begin; i < end; ++i) {
		const DrawItem& item = m_drawItems[i];
		const bool skinned = item.skin.isValid();
		const uint32_t sides = item.material->isDoubleSided() ? 1 : 0;
		RHI::PipelineHandle pipeline = item.pipeline;
		if (mode == DrawMode::EntityId)
			pipeline = (skinned ? m_entityIdSkinnedPipelines : m_entityIdPipelines)[sides];
		else if (mode == DrawMode::Normals)
			pipeline = (skinned ? m_normalsSkinnedPipelines : m_normalsPipelines)[sides];
		if (pipeline != boundPipeline) {
			commandList.setPipeline(pipeline);
			boundPipeline = pipeline;
		}
		if (mode == DrawMode::Lit && item.material->getResourceSet() != boundMaterial) {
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
		// Skin'li çizim: kemik matrisleri dünya uzayında, nesne verisi (push constant) kullanılmaz.
		if (skinned && item.skin != boundSkin) {
			commandList.bindResourceSet(2, item.skin);
			boundSkin = item.skin;
		}
		if (mode == DrawMode::EntityId)
			commandList.pushConstants(ObjectId{ *item.world, item.entity + 1, {} });
		else if (!skinned)
			commandList.pushConstants(ObjectData{ *item.world, *item.normalMatrix });
		commandList.drawIndexed(item.submesh->indexCount, 1, item.submesh->firstIndex, 0);
		if (mode == DrawMode::Lit)
			++m_stats.drawCalls;
	}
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

RHI::PipelineHandle SceneRenderer::getDebugViewPipeline(DebugViewMode mode, RHI::Format format) {
	const uint32_t key = (static_cast<uint32_t>(format) << 2) | static_cast<uint32_t>(mode);
	if (auto it = m_debugViewPipelines.find(key); it != m_debugViewPipelines.end())
		return it->second;
	RHI::GraphicsPipelineDesc desc;
	desc.shader = m_debugViewShaders[static_cast<uint32_t>(mode)];
	desc.rasterizer.cullMode = RHI::CullMode::None;
	desc.depthStencil = { .depthTest = false, .depthWrite = false };
	desc.colorFormats = { format };
	desc.debugName = "DebugView";
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_debugViewPipelines.emplace(key, pipeline);
	return pipeline;
}

size_t SceneRenderer::SetKeyHash::operator()(const SetKey& key) const {
	uint64_t hash = static_cast<uint64_t>(key.kind) * 0x9E3779B97F4A7C15ull;
	for (const uint64_t value : { key.texture, key.first, key.second, key.cascades, key.atlas, key.fog, key.aerial })
		hash = (hash ^ value) * 0xBF58476D1CE4E5B9ull + (hash >> 29);
	return static_cast<size_t>(hash);
}

RHI::ResourceSetHandle SceneRenderer::getResourceSet(SetKind kind, RHI::TextureHandle texture, RHI::BufferHandle first, RHI::BufferHandle second,
	RHI::TextureHandle cascades, RHI::TextureHandle atlas, RHI::TextureHandle fog, RHI::TextureHandle aerial) {
	const uint64_t frame = m_device.getFrameNumber();
	// Kullanılmayanlar (ör. boyutlanınca bırakılan eski texture'ların set'leri) temizlenir.
	std::erase_if(m_resourceSets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});

	if (kind == SetKind::Frame) {
		if (!cascades.isValid())
			cascades = m_defaultCascades;
		if (!atlas.isValid())
			atlas = m_defaultAtlas;
		if (!fog.isValid())
			fog = m_fog->getDefaultVolume();
		if (!aerial.isValid())
			aerial = m_fog->getDefaultVolume();
	}
	const SetKey key{ handleKey(texture), handleKey(first), handleKey(second), handleKey(cascades), handleKey(atlas), handleKey(fog), handleKey(aerial), kind };
	auto it = m_resourceSets.find(key);
	if (it == m_resourceSets.end()) {
		RHI::ResourceSetDesc desc;
		switch (kind) {
		case SetKind::Composite:
			// t0 + s0: sahne rengi, t1: pozlama
			desc.textures = { { .binding = 0, .texture = texture } };
			desc.samplers = { { .binding = 0, .sampler = m_compositeSampler } };
			desc.structuredBuffers = { { .binding = 1, .buffer = first } };
			desc.debugName = "Composite";
			break;
		case SetKind::DebugColor:
		case SetKind::DebugUNorm:
		case SetKind::DebugDepth:
		case SetKind::DebugVolume:
			// DebugView: biçim başına ayrı register (t0 renk, t1 UNorm, t2 derinlik, t3 3D), piksel piksel okunur.
			desc.textures = { { .binding = static_cast<uint32_t>(kind) - static_cast<uint32_t>(SetKind::DebugColor), .texture = texture } };
			desc.debugName = "DebugView";
			break;
		case SetKind::Histogram:
			desc.textures = { { .binding = 0, .texture = texture } };
			desc.storageBuffers = { { .binding = 0, .buffer = first } };
			desc.debugName = "LuminanceHistogram";
			break;
		case SetKind::Adapt:
			desc.structuredBuffers = { { .binding = 1, .buffer = first } };
			desc.storageBuffers = { { .binding = 1, .buffer = second } };
			desc.debugName = "AutoExposure";
			break;
		case SetKind::Frame:
			// SceneCommon.hlsli: b0 frame verisi, t0 BRDF tablosu, t1 yansıma küpü, t2 küresel harmonikler, t3 kaskatlar,
			// t4 gölge atlası, t5 sis hacmi, t6 hava perspektifi, s0 linear, s1 gölge karşılaştırması.
			desc.buffers = { { .binding = 0, .buffer = first } };
			desc.textures = { { .binding = 0, .texture = m_brdfLut }, { .binding = 1, .texture = texture }, { .binding = 3, .texture = cascades },
				{ .binding = 4, .texture = atlas }, { .binding = 5, .texture = fog }, { .binding = 6, .texture = aerial } };
			desc.samplers = { { .binding = 0, .sampler = m_sky->getLinearSampler() }, { .binding = 1, .sampler = m_shadowSampler } };
			desc.structuredBuffers = { { .binding = 2, .buffer = second } };
			desc.debugName = "SceneFrame";
			break;
		}
		it = m_resourceSets.emplace(key, CachedSet{ m_device.createResourceSet(desc), frame }).first;
	}
	it->second.lastUsedFrame = frame;
	return it->second.set;
}

SceneRenderer::ExposureState& SceneRenderer::getExposureState(const char* name) {
	const uint64_t frame = m_device.getFrameNumber();
	auto it = std::find_if(m_exposureStates.begin(), m_exposureStates.end(), [&](const ExposureState& state) { return state.name == name; });
	if (it == m_exposureStates.end()) {
		it = m_exposureStates.emplace(m_exposureStates.end());
		it->name = name;
		std::fill(std::begin(it->readbackFrame), std::end(it->readbackFrame), UINT64_MAX);
	}
	it->lastUsedFrame = frame;
	return *it;
}

void SceneRenderer::releaseUnusedExposureStates() {
	// Birkaç saniye çizilmeyen görünümün durumu bırakılır (yeniden çizilirse uyum baştan, anında).
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_exposureStates, [&](ExposureState& state) {
		const bool unused = frame > state.lastUsedFrame + 300;
		if (unused) {
			m_device.destroyBuffer(state.buffer);
			for (const RHI::BufferHandle readback : state.readback)
				m_device.destroyBuffer(readback);
		}
		return unused;
	});
}

bool SceneRenderer::getViewExposure(std::string_view viewName, ViewExposure& exposure) const {
	for (const ExposureState& state : m_exposureStates) {
		if (state.name == viewName) {
			exposure = state.last;
			return true;
		}
	}
	return false;
}

void SceneRenderer::extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms, SkyRenderer::Sun& sun) {
	const entt::registry& registry = SceneHost::getRegistry(scene);
	uniforms.lightDirection = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
	uniforms.lightColor = glm::vec4(0.0f);
	uniforms.lightCount = glm::uvec4(0);

	struct Candidate {
		float distanceSquared;
		LocalLightData data;
		bool shadows;
		ShadowRenderer::LocalLight shadow;
	};
	m_shadowLocals.clear();
	m_shadowLightSlots.clear();
	m_hasDirectionalShadow = false;
	const auto resolution = [](ShadowResolution value, uint32_t low) { return low << std::min(static_cast<uint32_t>(value), 2u); };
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
			// Sahnenin "güneşi": ilk aktif directional ışık.
			if (!hasDirectional) {
				hasDirectional = true;
				uniforms.lightDirection = glm::vec4(direction, 0.0f);
				uniforms.lightColor = glm::vec4(radiance, 1.0f);
				sun.direction = -direction;
				sun.radiance = radiance;
				if (light.shadows) {
					m_hasDirectionalShadow = true;
					m_directionalShadow = { direction, light.shadowStrength, light.shadowBias, light.shadowNormalBias, light.shadowDistance,
						resolution(light.shadowResolution, 1024) };
				}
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
		ShadowRenderer::LocalLight shadow;
		shadow.position = position;
		shadow.direction = direction;
		shadow.range = data.position.w;
		shadow.spot = light.type == LightType::Spot;
		shadow.halfAngle = halfAngle;
		shadow.strength = light.shadowStrength;
		shadow.bias = light.shadowBias;
		shadow.normalBias = light.shadowNormalBias;
		shadow.resolution = resolution(light.shadowResolution, 256);
		shadow.priority = glm::dot(offset, offset);
		locals.push_back({ glm::dot(offset, offset), data, light.shadows, shadow });
	}
	// Sınırdan fazlaysa kameraya en yakınlar.
	if (locals.size() > MaxLocalLights) {
		std::partial_sort(locals.begin(), locals.begin() + MaxLocalLights, locals.end(),
			[](const Candidate& a, const Candidate& b) { return a.distanceSquared < b.distanceSquared; });
		locals.resize(MaxLocalLights);
	}
	for (size_t i = 0; i < locals.size(); ++i) {
		uniforms.lights[i] = locals[i].data;
		if (locals[i].shadows) {
			m_shadowLocals.push_back(locals[i].shadow);
			m_shadowLightSlots.push_back(static_cast<uint32_t>(i));
		}
	}
	uniforms.lightCount.x = static_cast<uint32_t>(locals.size());
	m_stats.lights = lightCount;

	const Environment& environment = scene.getEnvironment();
	uniforms.ambientColor = glm::vec4(linearColor(environment.ambientColor) * environment.ambientIntensity, 1.0f);
}

void SceneRenderer::applySky(const Environment& environment, const RenderView& view, const SkyRenderer::Sun& sun, FrameUniforms& uniforms) {
	const float altitude = Atmosphere::altitudeKm(view.cameraPosition.y);
	const float intensity = std::max(environment.skyIntensity, 0.0f);
	const float sunRadius = glm::radians(std::clamp(environment.sunSize, 0.1f, 10.0f) * 0.5f);
	uniforms.inverseViewProjection = glm::inverse(view.getGpuViewProjection());
	uniforms.sunDirection = glm::vec4(sun.direction, std::cos(sunRadius));
	uniforms.skyParams = glm::vec4(static_cast<float>(environment.sky), glm::radians(environment.skyRotation), intensity, 0.0f);
	uniforms.skyExtra = glm::vec4(altitude, 0.0f, 0.0f, 0.0f);
	if (environment.sky != SkyMode::Atmosphere || glm::dot(sun.radiance, sun.radiance) <= 0.0f)
		return;
	// Güneşin ışığı atmosferden geçerek gelir: ufka yaklaştıkça kızarır ve azalır, ufkun altında söner.
	const glm::vec3 transmittance = Atmosphere::transmittance(AtmosphereParams::earth(std::clamp(environment.atmosphereHaze, 0.0f, 10.0f)),
		altitude, sun.direction);
	uniforms.lightColor = glm::vec4(sun.radiance * transmittance, 1.0f);
	// Diskin parlaklığı: güneşin aydınlatması (π x ışık) / diskin katı açısı. Yarım duyarlıklı float'a sığsın diye sınırlı.
	const glm::vec3 disk = glm::pi<float>() * sun.radiance * transmittance * intensity / Atmosphere::sunSolidAngle(std::clamp(environment.sunSize, 0.1f, 10.0f));
	uniforms.sunDiskRadiance = glm::vec4(glm::min(disk, glm::vec3(30000.0f)), 0.0f);
}

void SceneRenderer::extractDrawItems(Scene& scene, const RenderView& view, bool collectCasters) {
	CATALYST_PROFILE_FUNCTION();
	const entt::registry& registry = SceneHost::getRegistry(scene);
	const Frustum frustum(view.getViewProjection());
	m_drawItems.clear();
	m_shadows->clearCasters();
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
		AABB bounds;
		bool visible = true;
		if (mesh.bounds.isValid()) {
			bounds = mesh.bounds.transformed(world.world);
			visible = !m_settings.frustumCulling || frustum.intersects(bounds);
			center = bounds.getCenter();
		}
		// Görüşün dışındaki nesne de görüşün içine gölge atabilir.
		const bool casts = collectCasters && renderer.castShadows;
		if (!visible) {
			++m_stats.culled;
			if (!casts)
				continue;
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
			// Saydamlar (AlphaMode::Blend) opak pipeline'la ama opaklardan sonra, arkadan öne çizilir; gölge atmazlar.
			const bool transparent = material->getAlphaMode() == AlphaMode::Blend;
			if (casts && !transparent)
				m_shadows->addCaster(mesh, mesh.submeshes[i], *material, world.world, {}, bounds);
			if (!visible)
				continue;
			const RHI::PipelineHandle pipeline = getMaterialPipeline(material->getShader(), material->isDoubleSided(), m_settings.wireframe);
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
		bool visible = true;
		if (bounds.isValid()) {
			visible = !m_settings.frustumCulling || frustum.intersects(bounds);
			center = bounds.getCenter();
		}
		const bool casts = collectCasters && renderer.castShadows;
		if (!visible) {
			++m_stats.culled;
			if (!casts)
				continue;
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
			const bool transparent = material->getAlphaMode() == AlphaMode::Blend;
			if (casts && !transparent)
				m_shadows->addCaster(mesh, mesh.submeshes[i], *material, skinned ? Identity : world.world, skin, bounds);
			if (!visible)
				continue;
			const RHI::PipelineHandle pipeline = getMaterialPipeline(material->getShader(), material->isDoubleSided(), m_settings.wireframe, skinned);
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
	if (view.width == 0 || view.height == 0)
		return;
	RHI::Format outputFormat = RHI::Format::SwapchainColor;	// API değişince pipeline o anki swapchain formatıyla kurulur
	const RHI::TextureDesc* outputDesc = nullptr;
	if (view.output.isValid()) {
		outputDesc = m_device.getTextureDesc(view.output);
		if (!outputDesc)
			return;
		outputFormat = outputDesc->format;
	}
	if (!beginView(view.name))
		return;
	const uint32_t viewIndex = m_viewIndex++;

	// Extract + prepare
	m_stats = {};
	SceneHost::updateTransforms(scene);
	FrameUniforms uniforms{};
	uniforms.viewProjection = view.getGpuViewProjection();
	uniforms.cameraPosition = glm::vec4(view.cameraPosition, 1.0f);
	SkyRenderer::Sun sun;
	extractLights(scene, view, uniforms, sun);
	applySky(scene.getEnvironment(), view, sun, uniforms);
	extractDrawItems(scene, view, true);
	const glm::vec3 forward = -glm::vec3(view.view[0][2], view.view[1][2], view.view[2][2]);
	uniforms.cameraForward = glm::vec4(glm::dot(forward, forward) > 0.0f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f), 0.0f);
	// Gölgeler: directional ışığı atmosferde sönmüşse (gece) haritası da çizilmez.
	const bool directionalShadow = m_hasDirectionalShadow && glm::dot(glm::vec3(uniforms.lightColor), glm::vec3(uniforms.lightColor)) > 0.0f;
	m_shadows->prepare(view, directionalShadow ? &m_directionalShadow : nullptr, m_shadowLocals, m_settings.showShadowCascades, uniforms.shadows);
	for (size_t i = 0; i < m_shadowLocals.size(); ++i)
		uniforms.lights[m_shadowLightSlots[i]].parameters.y = static_cast<float>(m_shadowLocals[i].shadowIndex + 1);
	// Sis ve hava perspektifi (hava perspektifi atmosferle; gökyüzü çizilmeyen önizlemelerde de).
	m_fog->prepare(scene, view, scene.getEnvironment().sky == SkyMode::Atmosphere, uniforms.fog);

	// Dünyadaki arayüzlerin (WorldSpace canvas) geometrisi pass'lerden önce hazırlanır.
	const bool worldUI = m_ui->prepareWorld(scene, glm::vec2(static_cast<float>(view.width), static_cast<float>(view.height)));
	const bool debugLines = m_settings.debugDraw && view.debugDraw && !DebugDraw::getVertices().empty();
	m_gpuViewProjection = view.getGpuViewProjection();
	m_debugViewData = { 1.0f, view.nearPlane, view.farPlane, view.orthographic ? 1.0f : 0.0f };	// SceneColor: pozlamasız

	// Pozlama: otomatikte görünümün kalıcı buffer'ı (göz uyumu), sabitte çarpanı 1 olan buffer + 2^EV.
	releaseUnusedExposureStates();
	const Environment& environment = scene.getEnvironment();
	const bool autoExposure = environment.exposureMode == ExposureMode::Automatic;
	ExposureState& exposureState = getExposureState(view.name);
	ExposureParams exposureParams{};
	CompositeParams compositeParams{ autoExposure ? 1.0f : std::exp2(environment.exposure), static_cast<uint32_t>(environment.toneMapping), {} };
	if (autoExposure) {
		if (!exposureState.buffer.isValid()) {
			const glm::vec4 initial(1.0f, 0.0f, 0.0f, 0.0f);
			exposureState.buffer = m_device.createBuffer({ .size = sizeof(glm::vec4), .usage = RHI::BufferUsage::Storage | RHI::BufferUsage::CopySrc,
				.debugName = std::format("Exposure.{}", view.name) }, std::as_bytes(std::span(&initial, 1)));
			for (uint32_t i = 0; i < RHI::MaxFramesInFlight; ++i) {
				exposureState.readback[i] = m_device.createBuffer({ .size = sizeof(glm::vec4), .usage = RHI::BufferUsage::CopyDst,
					.memory = RHI::MemoryType::Readback, .recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
					.debugName = std::format("ExposureReadback.{}", view.name) });
			}
		}
		// MaxFramesInFlight frame önceki kopya artık okunabilir.
		const uint32_t frameSlot = m_device.getFrameIndex();
		if (exposureState.readbackFrame[frameSlot] != UINT64_MAX && exposureState.adapted) {
			glm::vec4 value(0.0f);
			if (m_device.readBuffer(exposureState.readback[frameSlot], std::as_writable_bytes(std::span(&value, 1))))
				exposureState.last = { value.y, value.z, std::exp2(value.w), true };
		}
		// Uyum: gerçek zamanla (oyun duraklasa da göz uyum sağlar). İlk frame ve adaptExposure kapalıyken anında.
		const auto now = std::chrono::steady_clock::now();
		const bool instant = !exposureState.adapted || !view.adaptExposure;
		const float dt = std::clamp(std::chrono::duration<float>(now - exposureState.lastUpdate).count(), 0.0f, 0.25f);
		const auto blend = [&](float speed) { return instant ? 1.0f : 1.0f - std::exp(-dt * std::max(speed, 0.0f)); };
		exposureState.lastUpdate = now;
		exposureState.adapted = true;
		exposureParams = { view.width, view.height, HistogramMinLog2, HistogramLog2Range, ExposureLowFraction, ExposureHighFraction,
			std::min(environment.autoExposureMin, environment.autoExposureMax), std::max(environment.autoExposureMin, environment.autoExposureMax),
			environment.exposure, blend(environment.brightAdaptationSpeed), blend(environment.darkAdaptationSpeed), std::log2(ExposureTargetLuminance) };
	}
	else {
		// Sabit: otomatiğe dönülünce uyum anında başlar.
		exposureState.adapted = false;
		exposureState.last = { environment.exposure, environment.exposure, 0.0f, false };
	}
	const RHI::BufferHandle exposureBuffer = autoExposure ? exposureState.buffer : m_unitExposure;
	const RHI::BufferHandle exposureReadback = autoExposure ? exposureState.readback[m_device.getFrameIndex()] : RHI::BufferHandle();
	if (autoExposure)
		exposureState.readbackFrame[m_device.getFrameIndex()] = m_device.getFrameNumber();
	// Opaklar önce (sıralama anahtarının en üst biti saydamlık).
	const size_t transparentBegin = static_cast<size_t>(std::partition_point(m_drawItems.begin(), m_drawItems.end(),
		[](const DrawItem& item) { return (item.sortKey >> 63) == 0; }) - m_drawItems.begin());

	// Graph
	RenderGraph& graph = m_graph;
	graph.reset(view.name);
	const RGTexture output = outputDesc ? graph.importTexture("Output", view.output, *outputDesc) : graph.importSwapchain(view.width, view.height);
	const RGTexture color = graph.createTexture({ .name = "SceneColor", .width = view.width, .height = view.height, .format = ColorFormat });
	const RGTexture depth = graph.createTexture({ .name = "SceneDepth", .width = view.width, .height = view.height, .format = DepthFormat });
	const glm::vec3 clear = linearColor(view.backgroundColor);

	// BRDF tablosu: ilk görünümde (ve cihaz yeniden kurulunca) bir kez üretilir, sonra yalnızca okunur.
	const RGTexture brdfLut = graph.importTexture("BrdfLut", m_brdfLut, *m_device.getTextureDesc(m_brdfLut));
	const RGTexture defaultCascades = graph.importTexture("DefaultShadowCascades", m_defaultCascades, *m_device.getTextureDesc(m_defaultCascades));
	const RGTexture defaultAtlas = graph.importTexture("DefaultShadowAtlas", m_defaultAtlas, *m_device.getTextureDesc(m_defaultAtlas));
	if (m_backendGeneration != m_device.getBackendGeneration()) {
		m_backendGeneration = m_device.getBackendGeneration();
		graph.addPass("BrdfLut", RGPassType::Compute).storageWrite(brdfLut).sideEffect()
			.execute([this](RGContext& context) {
				context.commandList.setComputePipeline(m_brdfLutPipeline);
				context.commandList.bindResourceSet(0, m_brdfLutSet);
				context.commandList.dispatch(BrdfLutSize / 8, BrdfLutSize / 8, 1);
			});
		graph.addPass("DefaultShadowCascades").depth(defaultCascades, RHI::LoadOp::Clear, 1.0f).sideEffect().execute([](RGContext&) {});
		graph.addPass("DefaultShadowAtlas").depth(defaultAtlas, RHI::LoadOp::Clear, 1.0f).sideEffect().execute([](RGContext&) {});
		// Pozlama buffer'ları da baştan yüklendi (çarpan 1): uyum yeniden anında.
		for (ExposureState& state : m_exposureStates) {
			state.adapted = false;
			std::fill(std::begin(state.readbackFrame), std::end(state.readbackFrame), UINT64_MAX);
		}
	}

	// Gökyüzü: LUT'lar ve (gökyüzü değiştiyse) ondan gelen ışık. Frame set'i görünümün gökyüzü ışığıyla.
	const SkyRenderer::ViewSky sky = m_sky->addPasses(graph, environment, sun, Atmosphere::altitudeKm(view.cameraPosition.y), view.drawSky);
	uniforms.skyParams.w = sky.environmentLighting ? 1.0f : 0.0f;
	uniforms.skyExtra.y = static_cast<float>(sky.equirectWidth);
	const uint32_t slot = m_device.getFrameIndex();
	m_device.updateBuffer(m_frameBuffers[slot][viewIndex], uniforms);
	// Frame set'i: gölgesiz (gökyüzü, çizgiler, debug) ve gölgeli (aydınlatan pass'ler; haritalar graph'ın geçici texture'ları).
	const RHI::BufferHandle frameBuffer = m_frameBuffers[slot][viewIndex];
	const RHI::ResourceSetHandle frameSet = getResourceSet(SetKind::Frame, sky.specular, frameBuffer, sky.diffuseSH);
	const RGTexture skySpecular = sky.specularTexture;
	const RGBuffer skyDiffuse = sky.diffuseBuffer;
	const ShadowRenderer::ViewShadows shadows = m_shadows->addPasses(graph);
	const RGTexture shadowCascades = shadows.cascades.isValid() ? shadows.cascades : defaultCascades;
	const RGTexture shadowAtlas = shadows.atlas.isValid() ? shadows.atlas : defaultAtlas;
	// Sis: ızgaranın ışığı gölge haritalarıyla (frame set'inde sis hacimleri boş).
	FogRenderer::PassInputs fogInputs;
	fogInputs.shadowFrameSet = [this, specular = sky.specular, frameBuffer, diffuseSH = sky.diffuseSH, shadowCascades, shadowAtlas](RGContext& context) {
		return getResourceSet(SetKind::Frame, specular, frameBuffer, diffuseSH, context.getTexture(shadowCascades), context.getTexture(shadowAtlas));
	};
	fogInputs.frameSet = frameSet;
	fogInputs.shadowCascades = shadowCascades;
	fogInputs.shadowAtlas = shadowAtlas;
	fogInputs.skyDiffuse = skyDiffuse;
	fogInputs.transmittance = sky.transmittance;
	fogInputs.multiScattering = sky.multiScattering;
	fogInputs.atmosphere = AtmosphereParams::earth(std::clamp(environment.atmosphereHaze, 0.0f, 10.0f));
	fogInputs.sunDirection = sun.direction;
	fogInputs.sunIlluminance = glm::pi<float>() * sun.radiance * std::max(environment.skyIntensity, 0.0f);
	fogInputs.altitudeKm = Atmosphere::altitudeKm(view.cameraPosition.y);
	const FogRenderer::ViewFog fog = m_fog->addPasses(graph, fogInputs);
	const RGTexture fogVolume = fog.volume;
	const RGTexture aerialPerspective = fog.aerialPerspective;
	// Aydınlatan pass'lerin frame set'i: gölge haritaları ve sis hacimleriyle (graph'ın texture'ları).
	const auto litFrameSet = [this, specular = sky.specular, frameBuffer, diffuseSH = sky.diffuseSH, shadowCascades, shadowAtlas, fogVolume,
		aerialPerspective](RGContext& context) {
		return getResourceSet(SetKind::Frame, specular, frameBuffer, diffuseSH, context.getTexture(shadowCascades), context.getTexture(shadowAtlas),
			fogVolume.isValid() ? context.getTexture(fogVolume) : RHI::TextureHandle(),
			aerialPerspective.isValid() ? context.getTexture(aerialPerspective) : RHI::TextureHandle());
	};
	const auto sampleFog = [&](RenderGraph::PassBuilder& pass) {
		if (fogVolume.isValid())
			pass.sample(fogVolume);
		if (aerialPerspective.isValid())
			pass.sample(aerialPerspective);
	};

	auto opaque = graph.addPass("Opaque");
	opaque.color(color, RHI::LoadOp::Clear, { clear.r, clear.g, clear.b, 1.0f })
		.depth(depth, RHI::LoadOp::Clear, 0.0f)
		.sample(brdfLut).sample(skySpecular).read(skyDiffuse).sample(shadowCascades).sample(shadowAtlas);
	sampleFog(opaque);
	opaque.execute([this, litFrameSet, transparentBegin](RGContext& context) {
		context.commandList.bindResourceSet(0, litFrameSet(context));
		submitDrawItems(context.commandList, 0, transparentBegin, DrawMode::Lit);
	});
	// Gökyüzü opaklardan sonra (yalnızca boş pikseller), saydamlardan önce (arkalarında görünsün).
	m_sky->addBackgroundPass(graph, sky, color, depth, frameSet);
	// Sis ve hava perspektifi opaklara ve gökyüzüne (saydamlar kendi shader'larında).
	m_fog->addApplyPass(graph, fog, color, depth, litFrameSet, { brdfLut, skySpecular, shadowCascades, shadowAtlas }, skyDiffuse);
	if (transparentBegin < m_drawItems.size()) {
		// Saydamlar arkadan öne, opakların derinliğiyle.
		auto transparent = graph.addPass("Transparent");
		transparent.color(color, RHI::LoadOp::Load).depth(depth, RHI::LoadOp::Load).sample(brdfLut).sample(skySpecular).read(skyDiffuse)
			.sample(shadowCascades).sample(shadowAtlas);
		sampleFog(transparent);
		transparent.execute([this, litFrameSet, transparentBegin](RGContext& context) {
			context.commandList.bindResourceSet(0, litFrameSet(context));
			submitDrawItems(context.commandList, transparentBegin, m_drawItems.size(), DrawMode::Lit);
		});
	}
	// Otomatik pozlama: sahnenin (debug çizgileri ve dünyadaki arayüz hariç) parlaklık histogramı -> görünümün pozlaması.
	const RGBuffer exposure = graph.importBuffer("Exposure", exposureBuffer, sizeof(glm::vec4));
	if (autoExposure) {
		const RGBuffer histogram = graph.createBuffer({ .name = "LuminanceHistogram", .size = HistogramBins * sizeof(uint32_t) });
		graph.addPass("LuminanceHistogram", RGPassType::Compute).sample(color).storageWrite(histogram)
			.execute([this, color, histogram, exposureParams](RGContext& context) {
				const RHI::BufferHandle bins = context.getBuffer(histogram);
				context.commandList.fillBuffer(bins, 0, 0, 0);
				context.commandList.setComputePipeline(m_histogramPipeline);
				context.commandList.bindResourceSet(0, getResourceSet(SetKind::Histogram, context.getTexture(color), bins));
				context.commandList.pushConstants(exposureParams);
				// 16x16 thread, her biri 2x2 bloktan bir piksel: grup başına 32x32 piksel.
				context.commandList.dispatch((exposureParams.width + 31) / 32, (exposureParams.height + 31) / 32);
			});
		graph.addPass("AutoExposure", RGPassType::Compute).read(histogram).storageWrite(exposure)
			.execute([this, histogram, exposure, exposureParams](RGContext& context) {
				context.commandList.setComputePipeline(m_adaptPipeline);
				context.commandList.bindResourceSet(0, getResourceSet(SetKind::Adapt, {}, context.getBuffer(histogram), context.getBuffer(exposure)));
				context.commandList.pushConstants(exposureParams);
				context.commandList.dispatch(1);
			});
		// Panel için CPU'ya kopya (MaxFramesInFlight frame sonra okunur).
		graph.addPass("ExposureReadback", RGPassType::Other).external(exposure).sideEffect()
			.execute([exposure, exposureReadback](RGContext& context) {
				context.commandList.copyBuffer(context.getBuffer(exposure), 0, exposureReadback, 0, sizeof(glm::vec4));
			});
	}
	if (debugLines || worldUI) {
		// Debug çizgileri ve dünyadaki arayüz: sahnenin derinliğiyle sınanır, derinlik yazmaz.
		graph.addPass("Overlays").color(color, RHI::LoadOp::Load).depthRead(depth)
			.execute([this, frameSet, debugLines, worldUI](RGContext& context) {
				context.commandList.bindResourceSet(0, frameSet);
				if (debugLines)
					drawDebugLines(context.commandList);
				if (worldUI)
					m_ui->drawWorld(context.commandList, m_gpuViewProjection);
			});
	}
	// Debug görünümü için normaller: yalnızca SceneNormals gösterilirken çalışır (yoksa graph atar).
	const RGTexture normals = graph.createTexture({ .name = "SceneNormals", .width = view.width, .height = view.height, .format = NormalsFormat });
	const RGTexture normalsDepth = graph.createTexture({ .name = "NormalsDepth", .width = view.width, .height = view.height, .format = DepthFormat });
	graph.addPass("Normals")
		.color(normals, RHI::LoadOp::Clear, { 0.5f, 0.5f, 0.5f, 1.0f })
		.depth(normalsDepth, RHI::LoadOp::Clear, 0.0f)
		.execute([this, frameSet](RGContext& context) {
			context.commandList.bindResourceSet(0, frameSet);
			submitDrawItems(context.commandList, 0, m_drawItems.size(), DrawMode::Normals);
		});
	graph.addPass("Composite").sample(color).read(exposure).color(output, RHI::LoadOp::DontCare)
		.execute([this, color, exposure, outputFormat, compositeParams](RGContext& context) {
			context.commandList.setPipeline(getCompositePipeline(outputFormat));
			context.commandList.bindResourceSet(0, getResourceSet(SetKind::Composite, context.getTexture(color), context.getBuffer(exposure)));
			context.commandList.pushConstants(compositeParams);
			context.commandList.draw(3);
		});
	if (view.debugTexture) {
		// Çıktıyı tamamen yeniden yazar: Composite (ve yalnızca ona katkısı olan pass'ler) atılır.
		const RGTexture shown = graph.findTexture(view.debugTexture);
		const RHI::Format format = shown.isValid() ? graph.getDesc(shown).format : RHI::Format::Unknown;
		const bool integer = format == RHI::Format::R32_UInt || format == RHI::Format::R32_SInt;
		// Düz 2D texture'lar ve 3D hacimler (dilimleri yan yana); gölge kaskatları gibi diziler ve küpler gösterilmez.
		const RHI::TextureDimension dimension = shown.isValid() ? graph.getDesc(shown).dimension : RHI::TextureDimension::Texture2D;
		const bool volume = dimension == RHI::TextureDimension::Texture3D;
		const bool flat = dimension == RHI::TextureDimension::Texture2D || (volume && !RHI::isDepthFormat(format));
		if (shown.isValid() && shown != output && !integer && flat) {
			DebugViewMode mode = DebugViewMode::UNorm;
			if (volume)
				mode = DebugViewMode::Volume;
			else if (RHI::isDepthFormat(format))
				mode = DebugViewMode::Depth;
			else if (format == RHI::Format::R11G11B10_Float || (format >= RHI::Format::R16_Float && format <= RHI::Format::R32G32B32A32_Float))
				mode = DebugViewMode::Color;
			graph.addPass("DebugView").sample(shown).color(output, RHI::LoadOp::DontCare)
				.execute([this, shown, mode, outputFormat](RGContext& context) {
					context.commandList.setPipeline(getDebugViewPipeline(mode, outputFormat));
					const auto kind = static_cast<SetKind>(static_cast<uint32_t>(SetKind::DebugColor) + static_cast<uint32_t>(mode));
					context.commandList.bindResourceSet(0, getResourceSet(kind, context.getTexture(shown)));
					context.commandList.pushConstants(m_debugViewData);
					context.commandList.draw(3);
				});
		}
	}
	graph.compile();
	graph.execute(commandList, m_pool);
	m_stats.shadowDrawCalls = m_shadows->getDrawCalls();
	storeGraphReport(view.name);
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
