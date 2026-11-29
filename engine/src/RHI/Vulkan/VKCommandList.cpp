#include "RHI/Vulkan/VKCommandList.h"
#include "RHI/Vulkan/VKBackend.h"
#include "RHI/Vulkan/VKResources.h"
#include "RHI/CommandValidation.h"
#include "RHI/RHIDevice.h"
#include "Core/Log/EngineLog.h"

#include <algorithm>
#include <bit>
#include <cstring>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	VkAttachmentLoadOp toVk(LoadOp op) {
		switch (op) {
		case LoadOp::Load:     return VK_ATTACHMENT_LOAD_OP_LOAD;
		case LoadOp::Clear:    return VK_ATTACHMENT_LOAD_OP_CLEAR;
		case LoadOp::DontCare: return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		}
		return VK_ATTACHMENT_LOAD_OP_LOAD;
	}

	VkAttachmentStoreOp toVk(StoreOp op) {
		return op == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
	}

	const VKTexture* nativeTexture(const Device& device, TextureHandle handle) {
		const Texture* texture = device.getTexture(handle);
		return (texture && texture->native) ? static_cast<const VKTexture*>(texture->native.get()) : nullptr;
	}

	const VKBuffer* nativeBuffer(const Device& device, BufferHandle handle) {
		const Buffer* buffer = device.getBuffer(handle);
		return (buffer && buffer->native) ? static_cast<const VKBuffer*>(buffer->native.get()) : nullptr;
	}
}

VKCommandList::VKCommandList(Device& device, VKBackend& backend) : m_device(device), m_backend(backend) {}

void VKCommandList::beginFrame(VkCommandBuffer commandBuffer) {
	m_commandBuffer = commandBuffer;
	m_inRendering = false;
	m_skipPass = false;
	m_swapchainRendered = false;
	// Yeni komut tamponunda hiçbir şey bağlı değil: CPU'da tutulan bağlamalar ilk çizimde yeniden kaydedilir.
	m_boundPipeline = VK_NULL_HANDLE;
	m_boundLayout = VK_NULL_HANDLE;
	m_dirtyVertexBuffers = (1u << MaxVertexBuffers) - 1;
	m_indexBufferDirty = true;
	m_dirtySets = (1u << MaxResourceSets) - 1;
	m_pushConstantsDirty = m_pushConstantExtent > 0;
	m_pipeline = nullptr;
}

void VKCommandList::endFrame() {
	if (m_inRendering) {
		CATALYST_CORE_ERROR("Vulkan: frame bitti ama render pass kapatılmadı (endRendering eksik).");
		endRendering();
	}
	if (!m_backend.hasSwapchainImage())
		return;
	// Sunulan görüntünün içeriği tanımlı olsun: bu frame swapchain'e hiç çizilmediyse siyaha temizle.
	if (!m_swapchainRendered) {
		RenderingInfo clear;
		clear.colorAttachments = { { .loadOp = LoadOp::Clear, .clearColor = { 0.0f, 0.0f, 0.0f, 1.0f } } };
		beginRendering(clear);
		endRendering();
	}
	VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
	barrier.dstAccessMask = VK_ACCESS_2_NONE;
	barrier.oldLayout = m_backend.swapchainImageLayout();
	barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = m_backend.getSwapchainImage();
	barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	Vulkan::BarrierBatch barriers;
	barriers.image(barrier);
	barriers.flush(m_commandBuffer);
	m_backend.swapchainImageLayout() = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
}

// --- Render pass ---

void VKCommandList::beginRendering(const RenderingInfo& info) {
	if (m_inRendering) {
		CATALYST_CORE_ERROR("beginRendering: önceki render pass kapatılmadı.");
		endRendering();
	}
	m_inRendering = true;
	m_skipPass = true;
	m_colorTargetCount = 0;
	m_depthTarget = nullptr;
	++m_stats.renderPasses;

	if (info.colorAttachments.size() > MaxColorAttachments) {
		CATALYST_CORE_ERROR("beginRendering: en fazla {0} color attachment olabilir.", MaxColorAttachments);
		return;
	}
	size_t textureTargets = 0;
	for (const ColorAttachment& attachment : info.colorAttachments)
		textureTargets += attachment.texture.isValid() ? 1 : 0;
	const bool depthIsTexture = info.hasDepth && info.depthAttachment.texture.isValid();
	m_toSwapchain = textureTargets == 0 && !depthIsTexture;
	if (!m_toSwapchain && (textureTargets != info.colorAttachments.size() || (info.hasDepth && !depthIsTexture))) {
		CATALYST_CORE_ERROR("beginRendering: swapchain ve texture hedefleri aynı pass'te kullanılamaz.");
		return;
	}
	if (m_toSwapchain && info.colorAttachments.size() > 1) {
		CATALYST_CORE_ERROR("beginRendering: swapchain'e tek color attachment ile çizilir.");
		return;
	}

	std::array<VkRenderingAttachmentInfo, MaxColorAttachments> colors{};
	VkRenderingAttachmentInfo depth{ VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
	bool depthHasStencil = false;
	Vulkan::BarrierBatch barriers;
	uint32_t width = 0, height = 0;

	const auto setupColor = [&](uint32_t index, VkImageView view, const ColorAttachment& attachment, Format format = Format::Unknown) {
		VkRenderingAttachmentInfo& color = colors[index];
		color = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
		color.imageView = view;
		color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		color.loadOp = toVk(attachment.loadOp);
		color.storeOp = toVk(attachment.storeOp);
		const ClearColor& clear = attachment.clearColor;
		if (format == Format::R32_UInt)
			color.clearValue.color.uint32[0] = static_cast<uint32_t>(clear.r);
		else if (format == Format::R32_SInt)
			color.clearValue.color.int32[0] = static_cast<int32_t>(clear.r);
		else
			color.clearValue.color = { { clear.r, clear.g, clear.b, clear.a } };
	};
	const auto setupDepth = [&](const VKTexture& texture) {
		depth.imageView = texture.attachmentView;
		depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		depth.loadOp = toVk(info.depthAttachment.loadOp);
		depth.storeOp = toVk(info.depthAttachment.storeOp);
		depth.clearValue.depthStencil = { info.depthAttachment.clearDepth, 0 };
		depthHasStencil = hasStencil(texture.rhiFormat);
		// Dinlenme düzeninden attachment düzenine (içerik yüklenmeyecekse atılır).
		barriers.image(texture.image, texture.aspect, texture.restingLayout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
			info.depthAttachment.loadOp != LoadOp::Load, 0, 1);
		m_depthTarget = &texture;
	};

	if (m_toSwapchain) {
		++m_stats.swapchainPasses;
		if (!m_backend.hasSwapchainImage())
			return;	// küçültülmüş pencere: pass'teki çizimler atlanır
		const VkExtent2D extent = m_backend.getSwapchainExtent();
		width = extent.width;
		height = extent.height;
		VkImageLayout& layout = m_backend.swapchainImageLayout();
		if (!info.colorAttachments.empty()) {
			const ColorAttachment& attachment = info.colorAttachments[0];
			// Alınan görüntü UNDEFINED'dır; semaforun beklediği aşamaya (COLOR_ATTACHMENT_OUTPUT) bağlanır.
			VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
			barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
			barrier.srcAccessMask = layout == VK_IMAGE_LAYOUT_UNDEFINED ? VK_ACCESS_2_NONE : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
			barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
			barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
			barrier.oldLayout = attachment.loadOp == LoadOp::Load ? layout : VK_IMAGE_LAYOUT_UNDEFINED;
			barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = m_backend.getSwapchainImage();
			barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			barriers.image(barrier);
			layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			setupColor(0, m_backend.getSwapchainImageView(), attachment);
			m_swapchainRendered = true;
		}
		if (info.hasDepth) {
			const VKTexture* swapchainDepth = m_backend.getSwapchainDepth();
			if (!swapchainDepth)
				return;
			setupDepth(*swapchainDepth);
		}
	}
	else {
		const auto resolveTarget = [&](TextureHandle handle, TextureUsage usage, const char* usageName) -> const VKTexture* {
			const VKTexture* texture = nativeTexture(m_device, handle);
			const TextureDesc* desc = m_device.getTextureDesc(handle);
			if (!texture || !desc)
				return nullptr;
			if (!hasFlag(desc->usage, usage)) {
				CATALYST_CORE_ERROR("beginRendering: '{0}' {1} kullanımıyla oluşturulmamış.", desc->debugName, usageName);
				return nullptr;
			}
			if (width == 0) {
				width = desc->width;
				height = desc->height;
			}
			else if (desc->width != width || desc->height != height) {
				CATALYST_CORE_ERROR("beginRendering: hedeflerin boyutları farklı ('{0}' {1}x{2}, beklenen {3}x{4}).",
					desc->debugName, desc->width, desc->height, width, height);
				return nullptr;
			}
			return texture;
		};
		for (uint32_t i = 0; i < info.colorAttachments.size(); ++i) {
			const ColorAttachment& attachment = info.colorAttachments[i];
			const VKTexture* texture = resolveTarget(attachment.texture, TextureUsage::ColorAttachment, "ColorAttachment");
			if (!texture)
				return;
			barriers.image(texture->image, texture->aspect, texture->restingLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				attachment.loadOp != LoadOp::Load, 0, 1);
			setupColor(i, texture->attachmentView, attachment, texture->rhiFormat);
			m_colorTargets[i] = texture;
		}
		m_colorTargetCount = static_cast<uint32_t>(info.colorAttachments.size());
		if (depthIsTexture) {
			const VKTexture* texture = resolveTarget(info.depthAttachment.texture, TextureUsage::DepthStencilAttachment, "DepthStencilAttachment");
			if (!texture) {
				m_colorTargetCount = 0;
				return;
			}
			setupDepth(*texture);
		}
	}

	barriers.flush(m_commandBuffer);

	VkRenderingInfo rendering{ VK_STRUCTURE_TYPE_RENDERING_INFO };
	rendering.renderArea = { { 0, 0 }, { width, height } };
	rendering.layerCount = 1;
	rendering.colorAttachmentCount = static_cast<uint32_t>(info.colorAttachments.size());
	rendering.pColorAttachments = colors.data();
	// Stencil depth ile aynı görüntüde; RHI'de henüz stencil durumu yok, yalnızca temizlenir.
	VkRenderingAttachmentInfo stencil = depth;
	stencil.loadOp = depth.loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	stencil.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	if (info.hasDepth) {
		rendering.pDepthAttachment = &depth;
		if (depthHasStencil)
			rendering.pStencilAttachment = &stencil;
	}
	vkCmdBeginRendering(m_commandBuffer, &rendering);

	m_targetWidth = width;
	m_targetHeight = height;
	m_skipPass = false;
	setViewport({ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f });
	setScissor({ 0, 0, width, height });
}

void VKCommandList::endRendering() {
	if (!m_inRendering)
		return;
	if (!m_skipPass) {
		vkCmdEndRendering(m_commandBuffer);
		// Texture hedefleri dinlenme düzenine döner (örneklenebilenler SHADER_READ_ONLY): sonraki pass'ler okuyabilir.
		Vulkan::BarrierBatch barriers;
		for (uint32_t i = 0; i < m_colorTargetCount; ++i) {
			const VKTexture& texture = *m_colorTargets[i];
			if (texture.restingLayout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
				barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, texture.restingLayout, false, 0, 1);
		}
		if (m_depthTarget && m_depthTarget->restingLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
			barriers.image(m_depthTarget->image, m_depthTarget->aspect, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, m_depthTarget->restingLayout, false, 0, 1);
		barriers.flush(m_commandBuffer);
	}
	m_inRendering = false;
	m_skipPass = false;
	m_colorTargetCount = 0;
	m_depthTarget = nullptr;
}

// --- Bağlamalar ---

void VKCommandList::setPipeline(PipelineHandle handle) {
	const GraphicsPipeline* pipeline = m_device.getPipeline(handle);
	const VKPipeline* native = (pipeline && pipeline->native) ? static_cast<const VKPipeline*>(pipeline->native.get()) : nullptr;
	if (native == m_pipeline && (!native || native->pipeline == m_boundPipeline))
		return;
	m_pipeline = native;
	if (!native)
		return;	// çizimler atlanacak (shader henüz derlenemedi)

	m_pipelinePushConstantSize = pipeline->pushConstantSize;
	++m_stats.pipelineChanges;
	if (native->pipeline != m_boundPipeline) {
		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, native->pipeline);
		m_boundPipeline = native->pipeline;
	}
	if (native->layout != m_boundLayout) {
		// Farklı layout: set'ler bu layout'a göre yeniden bağlanır, push constant'lar yeniden gönderilir.
		m_boundLayout = native->layout;
		m_dirtySets = (1u << MaxResourceSets) - 1;
		m_pushConstantsDirty = true;
	}
}

void VKCommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
	if (slot >= MaxVertexBuffers) {
		CATALYST_CORE_ERROR("setVertexBuffer: slot {0} >= {1}", slot, MaxVertexBuffers);
		return;
	}
	VertexBinding& binding = m_vertexBuffers[slot];
	if (binding.buffer == buffer && binding.offset == offset)
		return;
	binding = { buffer, offset };
	m_dirtyVertexBuffers |= 1u << slot;
}

void VKCommandList::setIndexBuffer(BufferHandle buffer, IndexType indexType, uint64_t offset) {
	if (m_indexBuffer == buffer && m_indexType == indexType && m_indexOffset == offset)
		return;
	m_indexBuffer = buffer;
	m_indexType = indexType;
	m_indexOffset = offset;
	m_indexBufferDirty = true;
}

void VKCommandList::bindResourceSet(uint32_t set, ResourceSetHandle handle) {
	if (!m_device.getResourceSet(handle)) {
		CATALYST_CORE_WARN("bindResourceSet: geçersiz ResourceSetHandle.");
		return;
	}
	if (set >= MaxResourceSets) {
		CATALYST_CORE_ERROR("bindResourceSet: set {0} >= {1}", set, MaxResourceSets);
		return;
	}
	if (m_boundSets[set] == handle)
		return;
	m_boundSets[set] = handle;
	m_dirtySets |= 1u << set;
}

void VKCommandList::pushConstantData(const void* data, uint32_t size, uint32_t offset) {
	if (offset + size > MaxPushConstantSize) {
		CATALYST_CORE_ERROR("pushConstants: {0}+{1} bayt, en fazla {2} olabilir.", offset, size, MaxPushConstantSize);
		return;
	}
	std::memcpy(m_pushConstants.data() + offset, data, size);
	m_pushConstantExtent = std::max(m_pushConstantExtent, offset + size);
	m_pushConstantsDirty = true;
}

void VKCommandList::setViewport(const Viewport& viewport) {
	// RHI: sol üst orijin, NDC'de y yukarı. Negatif yükseklik y'yi çevirir (VK_KHR_maintenance1, 1.1'den beri çekirdekte):
	// GL ile aynı projeksiyon matrisi ve aynı sarılma yönü kullanılır.
	const VkViewport vk{ viewport.x, viewport.y + viewport.height, viewport.width, -viewport.height, viewport.minDepth, viewport.maxDepth };
	vkCmdSetViewport(m_commandBuffer, 0, 1, &vk);
}

void VKCommandList::setScissor(const Rect& scissor) {
	// Vulkan negatif offset kabul etmez: taşan kısım kırpılır.
	int64_t x = scissor.x, y = scissor.y, width = scissor.width, height = scissor.height;
	if (x < 0) { width += x; x = 0; }
	if (y < 0) { height += y; y = 0; }
	const VkRect2D vk{ { static_cast<int32_t>(x), static_cast<int32_t>(y) },
		{ static_cast<uint32_t>(std::max<int64_t>(width, 0)), static_cast<uint32_t>(std::max<int64_t>(height, 0)) } };
	vkCmdSetScissor(m_commandBuffer, 0, 1, &vk);
}

// --- Çizim ---

bool VKCommandList::prepareDraw(bool indexed) {
	if (!m_pipeline || m_skipPass || !m_inRendering) {
		++m_stats.skippedDraws;
		return false;
	}

	for (uint32_t slot = 0; slot < m_pipeline->vertexBindingCount; ++slot) {
		const uint32_t bit = 1u << slot;
		if (!(m_dirtyVertexBuffers & bit))
			continue;
		const VKBuffer* buffer = nativeBuffer(m_device, m_vertexBuffers[slot].buffer);
		if (!buffer) {
			++m_stats.skippedDraws;	// Vulkan'da boş vertex buffer bağlanamaz
			return false;
		}
		vkCmdBindVertexBuffers(m_commandBuffer, slot, 1, &buffer->buffer, &m_vertexBuffers[slot].offset);
		m_dirtyVertexBuffers &= ~bit;
	}
	if (indexed && m_indexBufferDirty) {
		const VKBuffer* buffer = nativeBuffer(m_device, m_indexBuffer);
		if (!buffer) {
			++m_stats.skippedDraws;
			return false;
		}
		vkCmdBindIndexBuffer(m_commandBuffer, buffer->buffer, m_indexOffset, m_indexType == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
		m_indexBufferDirty = false;
	}

	// Pipeline'ın kullandığı set'ler: ResourceSet'in bu layout için descriptor set'i (yoksa boş kaynaklı yedek).
	uint32_t sets = m_pipeline->usedSets & m_dirtySets;
	while (sets) {
		const uint32_t set = static_cast<uint32_t>(std::countr_zero(sets));
		sets &= sets - 1;
		const VKSetLayout& layout = *m_pipeline->setLayouts[set];
		VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
		if (const ResourceSet* resourceSet = m_device.getResourceSet(m_boundSets[set]); resourceSet && resourceSet->native)
			descriptorSet = m_backend.getDescriptorSet(static_cast<const VKResourceSet&>(*resourceSet->native), layout);
		if (!descriptorSet)
			descriptorSet = m_backend.getFallbackDescriptorSet(layout);
		if (!descriptorSet) {
			++m_stats.skippedDraws;
			return false;
		}
		vkCmdBindDescriptorSets(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline->layout, set, 1, &descriptorSet, 0, nullptr);
		m_dirtySets &= ~(1u << set);
	}

	if (m_pushConstantsDirty) {
		const uint32_t size = std::min((std::max(m_pushConstantExtent, m_pipelinePushConstantSize) + 3u) & ~3u, MaxPushConstantSize);
		if (size > 0)
			vkCmdPushConstants(m_commandBuffer, m_pipeline->layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, size, m_pushConstants.data());
		m_pushConstantsDirty = false;
	}
	return true;
}

void VKCommandList::countPrimitives(uint32_t count, uint32_t instanceCount) {
	++m_stats.drawCalls;
	switch (m_pipeline->topology) {
	case PrimitiveTopology::TriangleList:  m_stats.triangles += count / 3 * instanceCount; break;
	case PrimitiveTopology::TriangleStrip: m_stats.triangles += (count >= 3 ? count - 2 : 0) * instanceCount; break;
	default: break;
	}
}

void VKCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
	if (!prepareDraw(false))
		return;
	vkCmdDraw(m_commandBuffer, vertexCount, instanceCount, firstVertex, firstInstance);
	countPrimitives(vertexCount, instanceCount);
}

void VKCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) {
	if (!prepareDraw(true))
		return;
	vkCmdDrawIndexed(m_commandBuffer, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
	countPrimitives(indexCount, instanceCount);
}

// --- Kopyalar ---

bool VKCommandList::checkOutsideRendering(const char* command) const {
	if (m_inRendering) {
		CATALYST_CORE_ERROR("{0}: render pass içinde (beginRendering/endRendering arasında) çağrılamaz.", command);
		return false;
	}
	return true;
}

void VKCommandList::copyBuffer(BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset, uint64_t size) {
	Validation::BufferCopy copy;
	if (!checkOutsideRendering("copyBuffer") || !Validation::bufferCopy(m_device, source, sourceOffset, destination, destinationOffset, size, copy))
		return;
	Vulkan::BarrierBatch barriers;
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
	barriers.flush(m_commandBuffer);
	const VkBufferCopy region{ sourceOffset, destinationOffset, size };
	vkCmdCopyBuffer(m_commandBuffer, static_cast<const VKBuffer&>(*copy.source->native).buffer,
		static_cast<const VKBuffer&>(*copy.destination->native).buffer, 1, &region);
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
	barriers.flush(m_commandBuffer);
	++m_stats.copies;
}

void VKCommandList::copyTextureToBuffer(TextureHandle source, uint32_t mipLevel, const TextureRegion& region, BufferHandle destination,
	uint64_t destinationOffset) {
	Validation::TextureBufferCopy copy;
	if (!checkOutsideRendering("copyTextureToBuffer")
		|| !Validation::textureBufferCopy(m_device, "copyTextureToBuffer", source, mipLevel, region, destination, destinationOffset, copy))
		return;
	const auto& texture = static_cast<const VKTexture&>(*copy.texture->native);
	const auto& buffer = static_cast<const VKBuffer&>(*copy.buffer->native);

	Vulkan::BarrierBatch barriers;
	barriers.image(texture.image, texture.aspect, texture.restingLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, false, mipLevel, 1);
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	barriers.flush(m_commandBuffer);

	VkBufferImageCopy vkRegion{};
	vkRegion.bufferOffset = destinationOffset;
	vkRegion.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, 0, 1 };
	vkRegion.imageOffset = { static_cast<int32_t>(copy.region.x), static_cast<int32_t>(copy.region.y), 0 };
	vkRegion.imageExtent = { copy.region.width, copy.region.height, 1 };
	vkCmdCopyImageToBuffer(m_commandBuffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &vkRegion);

	barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texture.restingLayout, false, mipLevel, 1);
	// Readback: CPU, frame'in fence'i beklendikten sonra okur.
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
	barriers.flush(m_commandBuffer);
	++m_stats.copies;
}

void VKCommandList::copyBufferToTexture(BufferHandle source, uint64_t sourceOffset, TextureHandle destination, uint32_t mipLevel,
	const TextureRegion& region) {
	Validation::TextureBufferCopy copy;
	if (!checkOutsideRendering("copyBufferToTexture")
		|| !Validation::textureBufferCopy(m_device, "copyBufferToTexture", destination, mipLevel, region, source, sourceOffset, copy))
		return;
	const auto& texture = static_cast<const VKTexture&>(*copy.texture->native);
	const auto& buffer = static_cast<const VKBuffer&>(*copy.buffer->native);

	Vulkan::BarrierBatch barriers;
	barriers.image(texture.image, texture.aspect, texture.restingLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, false, mipLevel, 1);
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
	barriers.flush(m_commandBuffer);

	VkBufferImageCopy vkRegion{};
	vkRegion.bufferOffset = sourceOffset;
	vkRegion.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, 0, 1 };
	vkRegion.imageOffset = { static_cast<int32_t>(copy.region.x), static_cast<int32_t>(copy.region.y), 0 };
	vkRegion.imageExtent = { copy.region.width, copy.region.height, 1 };
	vkCmdCopyBufferToImage(m_commandBuffer, buffer.buffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &vkRegion);

	barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, texture.restingLayout, false, mipLevel, 1);
	barriers.flush(m_commandBuffer);
	++m_stats.copies;
}

// --- Etiketler ---

void VKCommandList::beginLabel(const char* name) {
	if (!m_backend.hasDebugUtils())
		return;
	VkDebugUtilsLabelEXT label{ VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
	label.pLabelName = name;
	vkCmdBeginDebugUtilsLabelEXT(m_commandBuffer, &label);
}

void VKCommandList::endLabel() {
	if (m_backend.hasDebugUtils())
		vkCmdEndDebugUtilsLabelEXT(m_commandBuffer);
}
