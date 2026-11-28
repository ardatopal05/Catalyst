#include "UI/ImGuiRenderer.h"
#include "UI/ImGuiTextures.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cstring>
#include <format>

using namespace Catalyst;
using namespace Catalyst::UI;

namespace {
	static_assert(sizeof(ImDrawVert) == 20, "ImDrawVert düzeni vertex layout'uyla eşleşmeli (pos, uv, col).");
	constexpr RHI::IndexType ImGuiIndexType = sizeof(ImDrawIdx) == 2 ? RHI::IndexType::U16 : RHI::IndexType::U32;

	struct PushData {
		float scale[2];
		float translate[2];
	};

	// ImGui'nin standart "render durumunu sıfırla" çağrısının kimliği (çağrılmaz; çizim döngüsü tanır).
	void resetRenderStateCallback(const ImDrawList*, const ImDrawCmd*) {}
}

ImGuiRenderer::ImGuiRenderer(RHI::Device& device) : m_device(device) {
	ImGui::GetPlatformIO().DrawCallback_ResetRenderState = resetRenderStateCallback;
	m_shader = device.createShader({ .path = "engine://shaders/ImGui.hlsl", .debugName = "ImGui" });

	RHI::GraphicsPipelineDesc pipeline;
	pipeline.shader = m_shader;
	pipeline.vertexLayouts = { RHI::VertexLayout{
		{ RHI::ShaderDataType::Float2, "POSITION" },
		{ RHI::ShaderDataType::Float2, "TEXCOORD0" },
		{ RHI::ShaderDataType::UByte4Norm, "COLOR0" },
	} };
	pipeline.rasterizer.cullMode = RHI::CullMode::None;
	pipeline.depthStencil = { .depthTest = false, .depthWrite = false };
	pipeline.blend = {
		.enabled = true,
		.srcColor = RHI::BlendFactor::SrcAlpha, .dstColor = RHI::BlendFactor::OneMinusSrcAlpha,
		.srcAlpha = RHI::BlendFactor::One, .dstAlpha = RHI::BlendFactor::OneMinusSrcAlpha,
	};
	pipeline.colorFormats = { device.getSwapchainFormat() };
	pipeline.debugName = "ImGui";
	m_pipeline = device.createGraphicsPipeline(pipeline);

	m_sampler = device.createSampler({
		.mipFilter = RHI::Filter::Nearest,
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "ImGui",
	});
}

ImGuiRenderer::~ImGuiRenderer() {
	// ImGui'nin bu renderer'a oluşturttuğu texture'lar (yazı tipi atlası). RefCount > 1 ise başka bir context de kullanıyor.
	if (ImGui::GetCurrentContext()) {
		for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
			if (texture->RefCount == 1)
				destroyTexture(*texture);
	}
	for (auto& [id, cached] : m_resourceSets)
		m_device.destroyResourceSet(cached.set);
	m_resourceSets.clear();
	for (FrameBuffers& frame : m_frames) {
		m_device.destroyBuffer(frame.vertices);
		m_device.destroyBuffer(frame.indices);
	}
	m_device.destroySampler(m_sampler);
	m_device.destroyPipeline(m_pipeline);
	m_device.destroyShader(m_shader);
}

void ImGuiRenderer::updateTexture(ImTextureData& texture) {
	if (texture.Status == ImTextureStatus_WantCreate) {
		if (texture.Format != ImTextureFormat_RGBA32) {
			CATALYST_CORE_ERROR("ImGuiRenderer: yalnızca RGBA32 texture'lar destekleniyor.");
			texture.SetStatus(ImTextureStatus_Destroyed);
			return;
		}
		// Atlasın CPU kopyası ImGui'de de var, ama cihaz yeniden kurulunca ImGui texture'ı yeniden istemez:
		// RHI kopyayı tutar (RetainInitialData) ve kendisi yükler.
		const RHI::TextureHandle handle = m_device.createTexture({
			.width = static_cast<uint32_t>(texture.Width),
			.height = static_cast<uint32_t>(texture.Height),
			.format = RHI::Format::R8G8B8A8_UNorm,
			.usage = RHI::TextureUsage::Sampled,
			.debugName = std::format("ImGui.Texture{}", texture.UniqueID),
		}, std::span(static_cast<const std::byte*>(texture.GetPixels()), static_cast<size_t>(texture.GetSizeInBytes())));
		texture.SetTexID(toImTextureID(handle));
		texture.SetStatus(ImTextureStatus_OK);
	}
	else if (texture.Status == ImTextureStatus_WantUpdates) {
		const RHI::TextureHandle handle = fromImTextureID(texture.TexID);
		for (const ImTextureRect& rect : texture.Updates) {
			// Bölgenin satırları atlasta aralıklı: sıkı paketlenmiş bir kopyaya al.
			const size_t rowSize = static_cast<size_t>(rect.w) * static_cast<size_t>(texture.BytesPerPixel);
			m_textureStaging.resize(rowSize * rect.h);
			for (int row = 0; row < rect.h; ++row)
				std::memcpy(m_textureStaging.data() + row * rowSize, texture.GetPixelsAt(rect.x, rect.y + row), rowSize);
			m_device.updateTexture(handle, m_textureStaging, { rect.x, rect.y, rect.w, rect.h });
		}
		texture.SetStatus(ImTextureStatus_OK);
	}
	else if (texture.Status == ImTextureStatus_WantDestroy && texture.UnusedFrames > 0) {
		destroyTexture(texture);
	}
}

void ImGuiRenderer::destroyTexture(ImTextureData& texture) {
	// Silme ertelenir: GPU'nun hâlâ kullandığı frame'ler bitince gerçekten silinir.
	m_device.destroyTexture(fromImTextureID(texture.TexID));
	texture.SetTexID(ImTextureID_Invalid);
	texture.SetStatus(ImTextureStatus_Destroyed);
}

void ImGuiRenderer::ensureCapacity(RHI::BufferHandle& buffer, uint64_t& capacity, uint64_t required, RHI::BufferUsage usage, const char* name) {
	if (buffer.isValid() && capacity >= required)
		return;
	m_device.destroyBuffer(buffer);
	capacity = std::max<uint64_t>(required + required / 2, 64 * 1024);
	// Her frame baştan yazılır: kopya tutulmaz, frame yuvası başına ayrı buffer (GPU önceki frame'i okurken üzerine yazılmasın).
	buffer = m_device.createBuffer({
		.size = capacity,
		.usage = usage,
		.memory = RHI::MemoryType::Upload,
		.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
		.debugName = name,
	});
}

RHI::ResourceSetHandle ImGuiRenderer::getResourceSet(uint64_t textureId) {
	auto it = m_resourceSets.find(textureId);
	if (it == m_resourceSets.end()) {
		const RHI::TextureHandle texture = fromImTextureID(textureId);
		if (!m_device.getTextureDesc(texture))
			return {};	// texture silinmiş
		const RHI::ResourceSetHandle set = m_device.createResourceSet({
			.textures = { { .binding = 0, .texture = texture } },
			.samplers = { { .binding = 0, .sampler = m_sampler } },
			.debugName = "ImGui.Texture",
		});
		it = m_resourceSets.emplace(textureId, CachedResourceSet{ set, 0 }).first;
	}
	it->second.lastUsedFrame = m_device.getFrameNumber();
	return it->second.set;
}

void ImGuiRenderer::purgeUnusedResourceSets() {
	const uint64_t frame = m_device.getFrameNumber();
	std::erase_if(m_resourceSets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});
}

void ImGuiRenderer::setupRenderState(RHI::CommandList& commandList, const ImDrawData& drawData, const FrameBuffers& buffers) {
	commandList.setPipeline(m_pipeline);
	commandList.setVertexBuffer(0, buffers.vertices);
	commandList.setIndexBuffer(buffers.indices, ImGuiIndexType);

	const float width = drawData.DisplaySize.x, height = drawData.DisplaySize.y;
	const PushData push{
		{ 2.0f / width, -2.0f / height },
		{ -1.0f - drawData.DisplayPos.x * 2.0f / width, 1.0f + drawData.DisplayPos.y * 2.0f / height },
	};
	commandList.pushConstants(push);
	commandList.setViewport({ 0.0f, 0.0f, width * drawData.FramebufferScale.x, height * drawData.FramebufferScale.y });
}

void ImGuiRenderer::render(RHI::CommandList& commandList, ImDrawData* drawData) {
	CATALYST_PROFILE_FUNCTION();
	if (!drawData)
		return;

	// 1) Texture istekleri (çizimden önce: yeni glifler bu frame'de kullanılıyor olabilir)
	if (drawData->Textures) {
		for (ImTextureData* texture : *drawData->Textures)
			if (texture->Status != ImTextureStatus_OK)
				updateTexture(*texture);
	}
	purgeUnusedResourceSets();

	const int framebufferWidth = static_cast<int>(drawData->DisplaySize.x * drawData->FramebufferScale.x);
	const int framebufferHeight = static_cast<int>(drawData->DisplaySize.y * drawData->FramebufferScale.y);
	if (framebufferWidth <= 0 || framebufferHeight <= 0)
		return;

	// 2) Bütün listelerin köşe ve indeksleri tek buffer'a (frame yuvasının kendi buffer'ı)
	FrameBuffers& buffers = m_frames[m_device.getFrameIndex()];
	if (drawData->TotalVtxCount > 0) {
		const uint64_t vertexBytes = static_cast<uint64_t>(drawData->TotalVtxCount) * sizeof(ImDrawVert);
		const uint64_t indexBytes = static_cast<uint64_t>(drawData->TotalIdxCount) * sizeof(ImDrawIdx);
		ensureCapacity(buffers.vertices, buffers.vertexCapacity, vertexBytes, RHI::BufferUsage::Vertex, "ImGui.Vertices");
		ensureCapacity(buffers.indices, buffers.indexCapacity, indexBytes, RHI::BufferUsage::Index, "ImGui.Indices");

		m_vertexStaging.resize(vertexBytes);
		m_indexStaging.resize(indexBytes);
		size_t vertexOffset = 0, indexOffset = 0;
		for (const ImDrawList* list : drawData->CmdLists) {
			const size_t vertexSize = static_cast<size_t>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
			const size_t indexSize = static_cast<size_t>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
			std::memcpy(m_vertexStaging.data() + vertexOffset, list->VtxBuffer.Data, vertexSize);
			std::memcpy(m_indexStaging.data() + indexOffset, list->IdxBuffer.Data, indexSize);
			vertexOffset += vertexSize;
			indexOffset += indexSize;
		}
		m_device.updateBuffer(buffers.vertices, std::span<const std::byte>(m_vertexStaging));
		m_device.updateBuffer(buffers.indices, std::span<const std::byte>(m_indexStaging));
	}

	// 3) Çizim: swapchain'e, uygulamanın çizdiklerinin üstüne
	RHI::RenderingInfo rendering;
	const bool swapchainWritten = commandList.getStats().swapchainPasses > 0;
	rendering.colorAttachments = { {
		.loadOp = swapchainWritten ? RHI::LoadOp::Load : RHI::LoadOp::Clear,
		.clearColor = { 0.1f, 0.1f, 0.1f, 1.0f },
	} };
	RHI::ScopedLabel label(commandList, "ImGui");
	commandList.beginRendering(rendering);

	if (drawData->TotalVtxCount > 0) {
		setupRenderState(commandList, *drawData, buffers);

		const ImVec2 clipOffset = drawData->DisplayPos;
		const ImVec2 clipScale = drawData->FramebufferScale;
		RHI::ResourceSetHandle boundSet;
		uint32_t globalVertexOffset = 0, globalIndexOffset = 0;
		for (const ImDrawList* list : drawData->CmdLists) {
			for (const ImDrawCmd& command : list->CmdBuffer) {
				if (command.UserCallback) {
					if (command.UserCallback == resetRenderStateCallback) {
						setupRenderState(commandList, *drawData, buffers);
						boundSet = {};
					}
					else {
						command.UserCallback(list, &command);
					}
					continue;
				}

				// Kırpma dikdörtgeni: ImGui koordinatları -> framebuffer pikselleri (sol üst orijin)
				const float minX = std::max((command.ClipRect.x - clipOffset.x) * clipScale.x, 0.0f);
				const float minY = std::max((command.ClipRect.y - clipOffset.y) * clipScale.y, 0.0f);
				const float maxX = std::min((command.ClipRect.z - clipOffset.x) * clipScale.x, static_cast<float>(framebufferWidth));
				const float maxY = std::min((command.ClipRect.w - clipOffset.y) * clipScale.y, static_cast<float>(framebufferHeight));
				if (maxX <= minX || maxY <= minY)
					continue;

				const RHI::ResourceSetHandle set = getResourceSet(command.GetTexID());
				if (!set.isValid())
					continue;
				if (set != boundSet) {
					commandList.bindResourceSet(0, set);
					boundSet = set;
				}
				commandList.setScissor({ static_cast<int32_t>(minX), static_cast<int32_t>(minY),
					static_cast<uint32_t>(maxX - minX), static_cast<uint32_t>(maxY - minY) });
				commandList.drawIndexed(command.ElemCount, 1, command.IdxOffset + globalIndexOffset,
					static_cast<int32_t>(command.VtxOffset + globalVertexOffset));
			}
			globalVertexOffset += static_cast<uint32_t>(list->VtxBuffer.Size);
			globalIndexOffset += static_cast<uint32_t>(list->IdxBuffer.Size);
		}
	}
	commandList.endRendering();
}
