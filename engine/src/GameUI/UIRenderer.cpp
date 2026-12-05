#include "GameUI/UIRenderer.h"
#include "Asset/AssetManager.h"
#include "Catalyst/Scene/UI.h"
#include "Core/Profiler.h"
#include "GameUI/FontAtlas.h"
#include "Math/MathInterop.h"
#include "Renderer/SceneRenderer.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace Catalyst;

namespace {
	constexpr uint32_t FlagTextureSrgb = 1;
	constexpr uint32_t FlagLinearOutput = 2;
	constexpr float KindImage = 0.0f;
	constexpr float KindText = 1.0f;

	struct PushData {
		glm::mat4 transform;
		glm::vec4 params;	// x: uzaklık alanı, y: bayraklar
	};
	static_assert(sizeof(PushData) <= 128);

	uint32_t packColor(const Color& color) {
		const auto channel = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
		return channel(color.r) | (channel(color.g) << 8) | (channel(color.b) << 16) | (channel(color.a) << 24);
	}

	glm::mat4 toMatrix4(const glm::mat3& matrix) {
		glm::mat4 result(1.0f);
		result[0] = glm::vec4(matrix[0][0], matrix[0][1], 0.0f, 0.0f);
		result[1] = glm::vec4(matrix[1][0], matrix[1][1], 0.0f, 0.0f);
		result[3] = glm::vec4(matrix[2][0], matrix[2][1], 0.0f, 1.0f);
		return result;
	}

	Color multiply(const Color& a, const Color& b) {
		return { a.r * b.r, a.g * b.g, a.b * b.b, a.a * b.a };
	}
}

UIRenderer::UIRenderer(RHI::Device& device, AssetManager& assets) : m_device(device), m_assets(assets) {
	static_assert(sizeof(Vertex) == 48, "Vertex düzeni UI.hlsl'deki VSInput ile eşleşmeli.");
	m_shader = device.createShader({ .path = "engine://shaders/UI.hlsl", .debugName = "UI" });
	m_sampler = device.createSampler({
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "UI",
	});
}

UIRenderer::~UIRenderer() {
	for (auto& [key, cached] : m_sets)
		m_device.destroyResourceSet(cached.set);
	for (FrameArena& arena : m_arenas) {
		for (Chunk& chunk : arena.chunks) {
			m_device.destroyBuffer(chunk.vertices);
			m_device.destroyBuffer(chunk.indices);
		}
	}
	for (auto& [key, pipeline] : m_pipelines)
		m_device.destroyPipeline(pipeline);
	m_device.destroySampler(m_sampler);
	m_device.destroyShader(m_shader);
}

// --- Geometri ---

void UIRenderer::useTexture(DrawList& list, RHI::TextureHandle texture, uint32_t flags, float distanceRange) {
	const uint32_t canvasFirst = list.canvases.empty() ? 0 : list.canvases.back().firstBatch;
	if (list.batches.size() > canvasFirst) {
		const Batch& last = list.batches.back();
		if (last.texture == texture && last.flags == flags && last.distanceRange == distanceRange)
			return;
	}
	Batch batch;
	batch.texture = texture;
	batch.flags = flags;
	batch.distanceRange = distanceRange;
	batch.firstIndex = static_cast<uint32_t>(list.indices.size());
	list.batches.push_back(batch);
}

void UIRenderer::addQuad(DrawList& list, const glm::mat3& toCanvas, glm::vec2 min, glm::vec2 max, glm::vec2 uvMin, glm::vec2 uvMax, uint32_t color,
	uint32_t outlineColor, glm::vec2 center, glm::vec2 halfSize, float extra, float kind) {
	const uint32_t base = static_cast<uint32_t>(list.vertices.size());
	const glm::vec2 corners[4] = { { min.x, min.y }, { max.x, min.y }, { max.x, max.y }, { min.x, max.y } };
	const glm::vec2 uvs[4] = { { uvMin.x, uvMin.y }, { uvMax.x, uvMin.y }, { uvMax.x, uvMax.y }, { uvMin.x, uvMax.y } };
	for (int i = 0; i < 4; ++i) {
		Vertex vertex;
		vertex.position = UISystem::transformPoint(toCanvas, corners[i]);
		vertex.uv = uvs[i];
		vertex.color = color;
		vertex.outlineColor = outlineColor;
		vertex.shape = glm::vec4(corners[i] - center, halfSize);
		vertex.extra = glm::vec2(extra, kind);
		list.vertices.push_back(vertex);
	}
	for (const uint32_t index : { 0u, 1u, 2u, 0u, 2u, 3u })
		list.indices.push_back(base + index);
	list.batches.back().indexCount += 6;
	++m_lastQuads;
}

void UIRenderer::addImage(const UIElementLayout& element, Entity entity, DrawList& list, bool linearOutput) {
	const UIImage& image = *entity.getComponent<UIImage>();
	Color color = image.color;
	if (const UIButton* button = entity.getComponent<UIButton>())
		color = multiply(color, button->getCurrentColor());
	const float fill = std::clamp(image.fillAmount, 0.0f, 1.0f);
	if (color.a <= 0.0f || fill <= 0.0f || element.size.x <= 0.0f || element.size.y <= 0.0f)
		return;

	// Resim yoksa beyaz texture (düz renk). Atanmış resim henüz yükleniyorsa çizilmez (beyaz bir an görünmesin).
	const bool hasTexture = image.texture.getID().isValid();
	const TextureAsset* texture = m_assets.getTexture(hasTexture ? image.texture.getID() : BuiltinAssets::WhiteTexture);
	if (!texture || !texture->texture.isValid())
		return;
	const RHI::TextureDesc* desc = m_device.getTextureDesc(texture->texture);
	const uint32_t flags = (desc && RHI::isSRGBFormat(desc->format) ? FlagTextureSrgb : 0) | (linearOutput ? FlagLinearOutput : 0);

	glm::vec2 min(0.0f), max = element.size;
	if (image.preserveAspect && hasTexture && texture->width > 0 && texture->height > 0) {
		// Oranı bozmadan sığdır, ortala.
		const float aspect = static_cast<float>(texture->width) / static_cast<float>(texture->height);
		glm::vec2 fitted = element.size;
		if (fitted.x / fitted.y > aspect)
			fitted.x = fitted.y * aspect;
		else
			fitted.y = fitted.x / aspect;
		min = (element.size - fitted) * 0.5f;
		max = min + fitted;
	}
	max.x = min.x + (max.x - min.x) * fill;
	const glm::vec2 center = (min + max) * 0.5f, halfSize = (max - min) * 0.5f;
	const float radius = std::clamp(image.cornerRadius, 0.0f, std::min(halfSize.x, halfSize.y));
	useTexture(list, texture->texture, flags, 0.0f);
	addQuad(list, element.toCanvas, min, max, { 0.0f, 0.0f }, { fill, 1.0f }, packColor(color), 0, center, halfSize, radius, KindImage);
}

void UIRenderer::addText(const UIElementLayout& element, Entity entity, DrawList& list, bool linearOutput) {
	const UIText& text = *entity.getComponent<UIText>();
	if (text.text.empty() || text.color.a <= 0.0f && (text.outlineWidth <= 0.0f || text.outlineColor.a <= 0.0f))
		return;
	// Atanmış yazı tipi yoksa (ya da bulunamıyorsa) hazır yazı tipi.
	const FontAsset* font = text.font.isValid() ? m_assets.getFont(text.font.getID()) : nullptr;
	if (!font && !(text.font.isValid() && m_assets.isLoading(text.font.getID())))
		font = m_assets.getFont(BuiltinAssets::DefaultFont);
	if (!font || !font->data || !font->texture.isValid())
		return;
	const FontData& data = *font->data;

	TextLayoutSettings settings;
	settings.fontSize = text.fontSize;
	settings.boxSize = element.size;
	settings.alignment = text.alignment;
	settings.verticalAlignment = text.verticalAlignment;
	settings.wrap = text.wrap;
	settings.lineSpacing = text.lineSpacing;
	layoutText(data, text.text, settings, m_text);
	if (m_text.quads.empty())
		return;

	// Dış çizgi: UI pikseli -> uzaklık alanının birimi (yarım alan kenardan en uzak temsil edilebilen mesafe).
	float outline = 0.0f;
	if (text.outlineWidth > 0.0f && text.outlineColor.a > 0.0f && text.fontSize > 0.0f)
		outline = std::clamp(text.outlineWidth / text.fontSize * data.atlasEmSize / data.distanceRange, 0.0f, 0.49f);
	useTexture(list, font->texture, linearOutput ? FlagLinearOutput : 0, data.distanceRange);
	const uint32_t color = packColor(text.color), outlineColor = packColor(text.outlineColor);
	for (const TextGlyphQuad& quad : m_text.quads)
		addQuad(list, element.toCanvas, quad.min, quad.max, quad.uvMin, quad.uvMax, color, outlineColor, glm::vec2(0.0f), glm::vec2(0.0f), outline, KindText);
}

void UIRenderer::buildCanvas(const UILayout& layout, const UICanvasLayout& canvas, bool linearOutput, DrawList& list) {
	for (uint32_t i = canvas.firstElement; i < canvas.firstElement + canvas.elementCount; ++i) {
		const UIElementLayout& element = layout.elements[i];
		const Entity entity = element.entity;
		// Aynı nesnede resim önce, yazı üstte.
		if (entity.hasComponent<UIImage>())
			addImage(element, entity, list, linearOutput);
		if (entity.hasComponent<UIText>())
			addText(element, entity, list, linearOutput);
	}
}

// --- GPU ---

bool UIRenderer::upload(const DrawList& list, Allocation& allocation) {
	const uint64_t vertexBytes = list.vertices.size() * sizeof(Vertex);
	const uint64_t indexBytes = list.indices.size() * sizeof(uint32_t);
	if (vertexBytes == 0 || indexBytes == 0)
		return false;
	FrameArena& arena = m_arenas[m_device.getFrameIndex()];
	if (arena.frame != m_device.getFrameNumber()) {
		// Bu yuvanın önceki kullanımı GPU'da bitti: baştan yazılır.
		arena.frame = m_device.getFrameNumber();
		for (Chunk& chunk : arena.chunks)
			chunk.vertexUsed = chunk.indexUsed = 0;
	}
	Chunk* target = nullptr;
	for (Chunk& chunk : arena.chunks) {
		if (chunk.vertexUsed + vertexBytes <= chunk.vertexCapacity && chunk.indexUsed + indexBytes <= chunk.indexCapacity) {
			target = &chunk;
			break;
		}
	}
	if (!target) {
		Chunk chunk;
		chunk.vertexCapacity = std::max<uint64_t>(vertexBytes * 2, 256 * 1024);
		chunk.indexCapacity = std::max<uint64_t>(indexBytes * 2, 64 * 1024);
		// Her frame baştan yazılır: kopya tutulmaz.
		chunk.vertices = m_device.createBuffer({ .size = chunk.vertexCapacity, .usage = RHI::BufferUsage::Vertex, .memory = RHI::MemoryType::Upload,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "UI.Vertices" });
		chunk.indices = m_device.createBuffer({ .size = chunk.indexCapacity, .usage = RHI::BufferUsage::Index, .memory = RHI::MemoryType::Upload,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "UI.Indices" });
		arena.chunks.push_back(chunk);
		target = &arena.chunks.back();
	}
	m_device.updateBuffer(target->vertices, std::as_bytes(std::span(list.vertices)), target->vertexUsed);
	m_device.updateBuffer(target->indices, std::as_bytes(std::span(list.indices)), target->indexUsed);
	allocation.vertices = target->vertices;
	allocation.indices = target->indices;
	allocation.baseVertex = static_cast<uint32_t>(target->vertexUsed / sizeof(Vertex));
	allocation.firstIndex = static_cast<uint32_t>(target->indexUsed / sizeof(uint32_t));
	target->vertexUsed += vertexBytes;
	target->indexUsed += indexBytes;
	return true;
}

RHI::PipelineHandle UIRenderer::getPipeline(RHI::Format colorFormat, RHI::Format depthFormat) {
	const uint32_t key = (static_cast<uint32_t>(colorFormat) << 8) | static_cast<uint32_t>(depthFormat);
	if (const auto it = m_pipelines.find(key); it != m_pipelines.end())
		return it->second;
	RHI::GraphicsPipelineDesc desc;
	desc.shader = m_shader;
	desc.vertexLayouts = { RHI::VertexLayout{
		{ RHI::ShaderDataType::Float2, "POSITION" },
		{ RHI::ShaderDataType::Float2, "TEXCOORD0" },
		{ RHI::ShaderDataType::UByte4Norm, "COLOR0" },
		{ RHI::ShaderDataType::UByte4Norm, "COLOR1" },
		{ RHI::ShaderDataType::Float4, "TEXCOORD1" },
		{ RHI::ShaderDataType::Float2, "TEXCOORD2" },
	} };
	desc.rasterizer.cullMode = RHI::CullMode::None;
	const bool depth = depthFormat != RHI::Format::Unknown;
	// Dünya canvas'ı sahnenin derinliğiyle sınanır ama derinlik yazmaz (saydam yüzey).
	desc.depthStencil = { .depthTest = depth, .depthWrite = false, .depthCompare = RHI::CompareOp::GreaterOrEqual };	// reverse-Z
	desc.blend = {
		.enabled = true,
		.srcColor = RHI::BlendFactor::SrcAlpha, .dstColor = RHI::BlendFactor::OneMinusSrcAlpha,
		.srcAlpha = RHI::BlendFactor::One, .dstAlpha = RHI::BlendFactor::OneMinusSrcAlpha,
	};
	desc.colorFormats = { colorFormat };
	desc.depthFormat = depthFormat;
	desc.debugName = depth ? "UI.World" : "UI.Screen";
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_pipelines.emplace(key, pipeline);
	return pipeline;
}

RHI::ResourceSetHandle UIRenderer::getResourceSet(RHI::TextureHandle texture) {
	const uint64_t key = (static_cast<uint64_t>(texture.generation) << 32) | texture.index;
	auto it = m_sets.find(key);
	if (it == m_sets.end()) {
		const RHI::ResourceSetHandle set = m_device.createResourceSet({
			.textures = { { .binding = 0, .texture = texture } },
			.samplers = { { .binding = 0, .sampler = m_sampler } },
			.debugName = "UI.Texture",
		});
		it = m_sets.emplace(key, CachedSet{ set, 0 }).first;
	}
	it->second.lastUsedFrame = m_device.getFrameNumber();
	return it->second.set;
}

void UIRenderer::purgeUnusedSets() {
	// Texture silinip aynı handle yeniden kullanılmasın diye kullanılmayan set'ler bırakılır.
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_sets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});
}

void UIRenderer::draw(RHI::CommandList& commandList, const DrawList& list, const Allocation& allocation, RHI::PipelineHandle pipeline,
	const glm::mat4& viewProjection) {
	commandList.setPipeline(pipeline);
	commandList.setVertexBuffer(0, allocation.vertices);
	commandList.setIndexBuffer(allocation.indices, RHI::IndexType::U32);
	RHI::ResourceSetHandle bound;
	uint32_t drawCalls = 0;
	for (const CanvasDraw& canvas : list.canvases) {
		const glm::mat4 transform = viewProjection * canvas.canvasToTarget;
		for (uint32_t i = canvas.firstBatch; i < canvas.firstBatch + canvas.batchCount; ++i) {
			const Batch& batch = list.batches[i];
			if (batch.indexCount == 0 || !m_device.getTextureDesc(batch.texture))
				continue;
			const RHI::ResourceSetHandle set = getResourceSet(batch.texture);
			if (set != bound) {
				commandList.bindResourceSet(0, set);
				bound = set;
			}
			commandList.pushConstants(PushData{ transform, glm::vec4(batch.distanceRange, static_cast<float>(batch.flags), 0.0f, 0.0f) });
			commandList.drawIndexed(batch.indexCount, 1, allocation.firstIndex + batch.firstIndex, static_cast<int32_t>(allocation.baseVertex));
			++drawCalls;
		}
	}
	m_lastDrawCalls = drawCalls;
}

// --- Çizim ---

bool UIRenderer::renderScreen(RHI::CommandList& commandList, Scene& scene, RHI::TextureHandle target, glm::vec2 screenSize,
	const glm::mat3& screenToTarget) {
	CATALYST_PROFILE_FUNCTION();
	purgeUnusedSets();
	const RHI::TextureDesc* desc = m_device.getTextureDesc(target);
	if (!desc || desc->width == 0 || desc->height == 0)
		return false;
	UISystem::computeLayout(scene, screenSize, m_layout);
	m_screenList.clear();
	m_lastQuads = 0;
	m_lastDrawCalls = 0;
	// Hedef pikseli -> NDC (sol üst orijin, +Y aşağı).
	glm::mat3 toNdc(1.0f);
	toNdc[0][0] = 2.0f / static_cast<float>(desc->width);
	toNdc[1][1] = -2.0f / static_cast<float>(desc->height);
	toNdc[2] = glm::vec3(-1.0f, 1.0f, 1.0f);
	for (const UICanvasLayout& canvas : m_layout.canvases) {
		if (canvas.worldSpace)
			continue;
		CanvasDraw draw;
		draw.canvasToTarget = toMatrix4(toNdc * screenToTarget * canvas.toScreen);
		draw.firstBatch = static_cast<uint32_t>(m_screenList.batches.size());
		m_screenList.canvases.push_back(draw);
		buildCanvas(m_layout, canvas, false, m_screenList);
		m_screenList.canvases.back().batchCount = static_cast<uint32_t>(m_screenList.batches.size()) - draw.firstBatch;
	}
	Allocation allocation;
	if (!upload(m_screenList, allocation))
		return false;

	RHI::RenderingInfo rendering;
	rendering.colorAttachments = { { .texture = target, .loadOp = RHI::LoadOp::Load } };
	RHI::ScopedLabel label(commandList, "UI");
	commandList.beginRendering(rendering);
	draw(commandList, m_screenList, allocation, getPipeline(desc->format, RHI::Format::Unknown), glm::mat4(1.0f));
	commandList.endRendering();
	return true;
}

bool UIRenderer::prepareWorld(Scene& scene, glm::vec2 screenSize) {
	CATALYST_PROFILE_FUNCTION();
	m_worldList.clear();
	UISystem::computeLayout(scene, screenSize, m_layout);
	for (const UICanvasLayout& canvas : m_layout.canvases) {
		if (!canvas.worldSpace)
			continue;
		CanvasDraw draw;
		draw.canvasToTarget = canvas.toWorld;
		draw.firstBatch = static_cast<uint32_t>(m_worldList.batches.size());
		m_worldList.canvases.push_back(draw);
		buildCanvas(m_layout, canvas, true, m_worldList);
		m_worldList.canvases.back().batchCount = static_cast<uint32_t>(m_worldList.batches.size()) - draw.firstBatch;
	}
	return upload(m_worldList, m_worldAllocation);
}

void UIRenderer::drawWorld(RHI::CommandList& commandList, const glm::mat4& viewProjection) {
	if (m_worldList.indices.empty())
		return;
	RHI::ScopedLabel label(commandList, "UI.World");
	draw(commandList, m_worldList, m_worldAllocation, getPipeline(SceneRenderer::ColorFormat, SceneRenderer::DepthFormat), viewProjection);
}
