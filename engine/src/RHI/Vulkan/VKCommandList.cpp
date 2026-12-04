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

	constexpr uint32_t AllSets = (1u << MaxResourceSets) - 1;
}

VKCommandList::VKCommandList(Device& device, VKBackend& backend) : m_device(device), m_backend(backend) {}

void VKCommandList::beginFrame(VkCommandBuffer commandBuffer, VkQueryPool timestampPool) {
	m_commandBuffer = commandBuffer;
	m_timestampPool = timestampPool;
	m_inRendering = false;
	m_skipPass = false;
	m_swapchainRendered = false;
	// Yeni komut tamponunda hiçbir şey bağlı değil: CPU'da tutulan bağlamalar ilk çizimde yeniden kaydedilir.
	m_boundPipeline = VK_NULL_HANDLE;
	m_boundLayout = VK_NULL_HANDLE;
	m_boundComputePipeline = VK_NULL_HANDLE;
	m_boundComputeLayout = VK_NULL_HANDLE;
	m_dirtyVertexBuffers = (1u << MaxVertexBuffers) - 1;
	m_indexBufferDirty = true;
	m_dirtySets = AllSets;
	m_dirtyComputeSets = AllSets;
	m_pushConstantsDirty = m_pushConstantExtent > 0;
	m_computePushConstantsDirty = m_pushConstantExtent > 0;
	m_pipeline = nullptr;
	m_computePipeline = nullptr;
	m_appliedDepthWrite = -1;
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
	m_depthTarget = {};
	m_manualStates = info.manualStates;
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
	if (info.hasDepth && info.depthAttachment.readOnly && info.depthAttachment.loadOp != LoadOp::Load) {
		CATALYST_CORE_ERROR("beginRendering: salt okunur derinlik (readOnly) yüklenmeli (LoadOp::Load).");
		return;
	}
	m_depthReadOnly = info.hasDepth && info.depthAttachment.readOnly;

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
	const auto setupDepth = [&](const VKTexture& texture, uint32_t mipLevel, uint32_t layer) {
		const DepthAttachment& attachment = info.depthAttachment;
		// Salt okunur derinlik: test edilir, yazılmaz; aynı pass'te örneklenebilir (depth texture'ların örnekleme düzeni de bu).
		const VkImageLayout layout = attachment.readOnly ? VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		depth.imageView = texture.getAttachmentView(mipLevel, layer);
		depth.imageLayout = layout;
		depth.loadOp = toVk(attachment.loadOp);
		depth.storeOp = attachment.readOnly ? VK_ATTACHMENT_STORE_OP_NONE : toVk(attachment.storeOp);
		depth.clearValue.depthStencil = { attachment.clearDepth, 0 };
		depthHasStencil = hasStencil(texture.rhiFormat);
		// Dinlenme düzeninden attachment düzenine (içerik yüklenmeyecekse atılır).
		if (!info.manualStates)
			barriers.image(texture.image, texture.aspect, texture.restingLayout, layout, attachment.loadOp != LoadOp::Load, mipLevel, 1, layer, 1);
		m_depthTarget = { &texture, mipLevel, layer, layout };
	};

	if (m_toSwapchain) {
		++m_stats.swapchainPasses;
		if (!m_backend.hasSwapchainImage())
			return;	// küçültülmüş pencere: pass'teki çizimler atlanır
		const VkExtent2D extent = m_backend.getSwapchainExtent();
		width = extent.width;
		height = extent.height;
		if (info.hasDepth) {
			const VKTexture* swapchainDepth = m_backend.getSwapchainDepth();
			if (!swapchainDepth)
				return;
			setupDepth(*swapchainDepth, 0, 0);
		}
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
	}
	else {
		const auto resolveTarget = [&](TextureHandle handle, TextureUsage usage, const char* usageName, uint32_t mipLevel,
			uint32_t layer) -> const VKTexture* {
			const VKTexture* texture = nativeTexture(m_device, handle);
			const TextureDesc* desc = m_device.getTextureDesc(handle);
			if (!texture || !desc)
				return nullptr;
			if (!hasFlag(desc->usage, usage)) {
				CATALYST_CORE_ERROR("beginRendering: '{0}' {1} kullanımıyla oluşturulmamış.", desc->debugName, usageName);
				return nullptr;
			}
			if (mipLevel >= desc->mipLevels || layer >= desc->arrayLayers || desc->dimension == TextureDimension::Texture3D) {
				CATALYST_CORE_ERROR("beginRendering: '{0}' hedefinde mip {1} / katman {2} yok.", desc->debugName, mipLevel, layer);
				return nullptr;
			}
			const uint32_t targetWidth = mipSize(desc->width, mipLevel), targetHeight = mipSize(desc->height, mipLevel);
			if (width == 0) {
				width = targetWidth;
				height = targetHeight;
			}
			else if (targetWidth != width || targetHeight != height) {
				CATALYST_CORE_ERROR("beginRendering: hedeflerin boyutları farklı ('{0}' {1}x{2}, beklenen {3}x{4}).",
					desc->debugName, targetWidth, targetHeight, width, height);
				return nullptr;
			}
			return texture;
		};
		for (uint32_t i = 0; i < info.colorAttachments.size(); ++i) {
			const ColorAttachment& attachment = info.colorAttachments[i];
			const VKTexture* texture = resolveTarget(attachment.texture, TextureUsage::ColorAttachment, "ColorAttachment", attachment.mipLevel,
				attachment.arrayLayer);
			if (!texture)
				return;
			if (!info.manualStates)
				barriers.image(texture->image, texture->aspect, texture->restingLayout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
					attachment.loadOp != LoadOp::Load, attachment.mipLevel, 1, attachment.arrayLayer, 1);
			setupColor(i, texture->getAttachmentView(attachment.mipLevel, attachment.arrayLayer), attachment, texture->rhiFormat);
			m_colorTargets[i] = { texture, attachment.mipLevel, attachment.arrayLayer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
		}
		if (depthIsTexture) {
			const DepthAttachment& attachment = info.depthAttachment;
			const VKTexture* texture = resolveTarget(attachment.texture, TextureUsage::DepthStencilAttachment, "DepthStencilAttachment",
				attachment.mipLevel, attachment.arrayLayer);
			if (!texture)
				return;
			setupDepth(*texture, attachment.mipLevel, attachment.arrayLayer);
		}
		m_colorTargetCount = static_cast<uint32_t>(info.colorAttachments.size());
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
	stencil.storeOp = info.depthAttachment.readOnly ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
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
		// Texture hedefleri dinlenme düzenine döner (örneklenebilenler okunabilir düzene): sonraki pass'ler okuyabilir.
		// manualStates: hedefler attachment durumunda kalır, geçişleri çağıran (render graph) yapar.
		if (!m_manualStates) {
			Vulkan::BarrierBatch barriers;
			const auto restore = [&](const AttachmentTarget& target) {
				if (target.texture && target.texture->restingLayout != target.layout)
					barriers.image(target.texture->image, target.texture->aspect, target.layout, target.texture->restingLayout, false,
						target.mipLevel, 1, target.layer, 1);
			};
			for (uint32_t i = 0; i < m_colorTargetCount; ++i)
				restore(m_colorTargets[i]);
			restore(m_depthTarget);
			barriers.flush(m_commandBuffer);
		}
	}
	m_inRendering = false;
	m_skipPass = false;
	m_depthReadOnly = false;
	m_colorTargetCount = 0;
	m_depthTarget = {};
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
	if (native->resources.layout != m_boundLayout) {
		// Farklı layout: set'ler bu layout'a göre yeniden bağlanır, push constant'lar yeniden gönderilir.
		m_boundLayout = native->resources.layout;
		m_dirtySets = AllSets;
		m_pushConstantsDirty = true;
	}
}

void VKCommandList::setComputePipeline(ComputePipelineHandle handle) {
	const ComputePipeline* pipeline = m_device.getComputePipeline(handle);
	const VKComputePipeline* native = (pipeline && pipeline->native) ? static_cast<const VKComputePipeline*>(pipeline->native.get()) : nullptr;
	if (native == m_computePipeline && (!native || native->pipeline == m_boundComputePipeline))
		return;
	m_computePipeline = native;
	if (!native)
		return;	// dispatch'ler atlanacak (shader henüz derlenemedi)

	m_computePushConstantSize = pipeline->pushConstantSize;
	++m_stats.pipelineChanges;
	if (native->pipeline != m_boundComputePipeline) {
		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, native->pipeline);
		m_boundComputePipeline = native->pipeline;
	}
	if (native->resources.layout != m_boundComputeLayout) {
		m_boundComputeLayout = native->resources.layout;
		m_dirtyComputeSets = AllSets;
		m_computePushConstantsDirty = true;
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
	m_dirtyComputeSets |= 1u << set;
}

void VKCommandList::pushConstantData(const void* data, uint32_t size, uint32_t offset) {
	if (offset + size > MaxPushConstantSize) {
		CATALYST_CORE_ERROR("pushConstants: {0}+{1} bayt, en fazla {2} olabilir.", offset, size, MaxPushConstantSize);
		return;
	}
	std::memcpy(m_pushConstants.data() + offset, data, size);
	m_pushConstantExtent = std::max(m_pushConstantExtent, offset + size);
	m_pushConstantsDirty = true;
	m_computePushConstantsDirty = true;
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

bool VKCommandList::bindDescriptorSets(VkPipelineBindPoint bindPoint, const VKPipelineLayout& resources, uint32_t& dirtySets) {
	// Pipeline'ın kullandığı set'ler: ResourceSet'in bu layout için descriptor set'i (bağlanmamışsa boş kaynaklı yedek).
	uint32_t sets = resources.usedSets & dirtySets;
	while (sets) {
		const uint32_t set = static_cast<uint32_t>(std::countr_zero(sets));
		sets &= sets - 1;
		const VKSetLayout& layout = *resources.setLayouts[set];
		const ResourceSet* resourceSet = m_device.getResourceSet(m_boundSets[set]);
		const VkDescriptorSet descriptorSet = (resourceSet && resourceSet->native)
			? m_backend.getDescriptorSet(static_cast<const VKResourceSet&>(*resourceSet->native), layout)
			: m_backend.getFallbackDescriptorSet(layout);
		if (!descriptorSet)
			return false;
		vkCmdBindDescriptorSets(m_commandBuffer, bindPoint, resources.layout, set, 1, &descriptorSet, 0, nullptr);
		dirtySets &= ~(1u << set);
	}
	return true;
}

void VKCommandList::flushPushConstants(VkPipelineLayout layout, uint32_t pipelineSize) {
	const uint32_t size = std::min((std::max(m_pushConstantExtent, pipelineSize) + 3u) & ~3u, MaxPushConstantSize);
	if (size > 0)
		vkCmdPushConstants(m_commandBuffer, layout, Vulkan::AllShaderStages, 0, size, m_pushConstants.data());
}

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
	const int8_t depthWrite = (m_pipeline->depthWrite && !m_depthReadOnly) ? 1 : 0;
	if (depthWrite != m_appliedDepthWrite) {
		vkCmdSetDepthWriteEnable(m_commandBuffer, depthWrite ? VK_TRUE : VK_FALSE);
		m_appliedDepthWrite = depthWrite;
	}

	if (!bindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline->resources, m_dirtySets)) {
		++m_stats.skippedDraws;
		return false;
	}
	if (m_pushConstantsDirty) {
		flushPushConstants(m_pipeline->resources.layout, m_pipelinePushConstantSize);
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

void VKCommandList::recordDrawIndirect(bool indexed, BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	const char* command = indexed ? "drawIndexedIndirect" : "drawIndirect";
	uint64_t bytes = 0;
	if (drawCount == 0)
		return;
	if (!Validation::drawIndirectLayout(command, indexed, drawCount, stride, bytes)) {
		++m_stats.skippedDraws;
		return;
	}
	const Buffer* buffer = Validation::indirectArguments(m_device, command, arguments, offset, bytes);
	if (!buffer || (indexed && !Validation::indirectIndexOffset(command, m_indexOffset))) {
		++m_stats.skippedDraws;
		return;
	}
	if (!prepareDraw(indexed))
		return;
	const VkBuffer vkBuffer = static_cast<const VKBuffer&>(*buffer->native).buffer;
	// multiDrawIndirect yoksa her çizim ayrı komut.
	const uint32_t batch = m_backend.hasMultiDrawIndirect() ? drawCount : 1;
	for (uint32_t first = 0; first < drawCount; first += batch) {
		const uint64_t at = offset + static_cast<uint64_t>(first) * stride;
		if (indexed)
			vkCmdDrawIndexedIndirect(m_commandBuffer, vkBuffer, at, batch, stride);
		else
			vkCmdDrawIndirect(m_commandBuffer, vkBuffer, at, batch, stride);
	}
	m_stats.drawCalls += drawCount;
}

void VKCommandList::drawIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	recordDrawIndirect(false, arguments, offset, drawCount, stride);
}

void VKCommandList::drawIndexedIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	recordDrawIndirect(true, arguments, offset, drawCount, stride);
}

// --- Compute ---

bool VKCommandList::prepareDispatch(const char* command) {
	if (!checkOutsideRendering(command))
		return false;
	if (!m_computePipeline) {
		++m_stats.skippedDraws;
		return false;
	}
	if (!bindDescriptorSets(VK_PIPELINE_BIND_POINT_COMPUTE, m_computePipeline->resources, m_dirtyComputeSets)) {
		++m_stats.skippedDraws;
		return false;
	}
	if (m_computePushConstantsDirty) {
		flushPushConstants(m_computePipeline->resources.layout, m_computePushConstantSize);
		m_computePushConstantsDirty = false;
	}
	return true;
}

void VKCommandList::dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) {
	if (groupsX == 0 || groupsY == 0 || groupsZ == 0)
		return;
	const VkPhysicalDeviceLimits& limits = m_backend.getLimits();
	if (groupsX > limits.maxComputeWorkGroupCount[0] || groupsY > limits.maxComputeWorkGroupCount[1] || groupsZ > limits.maxComputeWorkGroupCount[2]) {
		CATALYST_CORE_ERROR("dispatch: {0}x{1}x{2} grup, en fazla {3}x{4}x{5}.", groupsX, groupsY, groupsZ, limits.maxComputeWorkGroupCount[0],
			limits.maxComputeWorkGroupCount[1], limits.maxComputeWorkGroupCount[2]);
		return;
	}
	if (!prepareDispatch("dispatch"))
		return;
	vkCmdDispatch(m_commandBuffer, groupsX, groupsY, groupsZ);
	++m_stats.dispatches;
}

void VKCommandList::dispatchIndirect(BufferHandle arguments, uint64_t offset) {
	const Buffer* buffer = Validation::indirectArguments(m_device, "dispatchIndirect", arguments, offset, sizeof(DispatchIndirectArguments));
	if (!buffer || !prepareDispatch("dispatchIndirect"))
		return;
	vkCmdDispatchIndirect(m_commandBuffer, static_cast<const VKBuffer&>(*buffer->native).buffer, offset);
	++m_stats.dispatches;
}

// --- Kaynak durumları ---

void VKCommandList::barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) {
	if (!checkOutsideRendering("barrier"))
		return;
	Vulkan::BarrierBatch batch;
	for (const TextureBarrier& request : textures) {
		const VKTexture* texture = nativeTexture(m_device, request.texture);
		const TextureDesc* desc = m_device.getTextureDesc(request.texture);
		if (!texture || !desc) {
			CATALYST_CORE_WARN("barrier: geçersiz TextureHandle.");
			continue;
		}
		const VkImageLayout oldLayout = texture->layoutFor(request.before);
		const VkImageLayout newLayout = texture->layoutFor(request.after);
		const bool depth = isDepthFormat(desc->format);
		const bool invalidAfter = request.after == ResourceState::Undefined || newLayout == VK_IMAGE_LAYOUT_UNDEFINED;
		const bool wrongKind = (depth && (request.before == ResourceState::ColorAttachment || request.after == ResourceState::ColorAttachment))
			|| (!depth && (request.before == ResourceState::DepthAttachment || request.after == ResourceState::DepthAttachment
				|| request.before == ResourceState::DepthRead || request.after == ResourceState::DepthRead));
		const bool notBefore = request.before != ResourceState::Undefined && oldLayout == VK_IMAGE_LAYOUT_UNDEFINED;
		if (invalidAfter || wrongKind || notBefore) {
			CATALYST_CORE_ERROR("barrier: '{0}' için geçersiz durum geçişi ({1} -> {2}).", desc->debugName, static_cast<int>(request.before),
				static_cast<int>(request.after));
			continue;
		}
		const TextureSubresource& subresource = request.subresource;
		if (subresource.baseMip >= desc->mipLevels || subresource.baseLayer >= desc->arrayLayers) {
			CATALYST_CORE_ERROR("barrier: '{0}' içinde mip {1} / katman {2} yok.", desc->debugName, subresource.baseMip, subresource.baseLayer);
			continue;
		}
		const Vulkan::StageAccess source = Vulkan::stateStageAccess(request.before, true);
		const Vulkan::StageAccess destination = Vulkan::stateStageAccess(request.after, false);
		VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
		barrier.srcStageMask = source.stage;
		barrier.srcAccessMask = source.access;
		barrier.dstStageMask = destination.stage;
		barrier.dstAccessMask = destination.access;
		barrier.oldLayout = oldLayout;
		barrier.newLayout = newLayout;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = texture->image;
		barrier.subresourceRange = { texture->aspect, subresource.baseMip, subresource.mipCount ? subresource.mipCount : VK_REMAINING_MIP_LEVELS,
			subresource.baseLayer, subresource.layerCount ? subresource.layerCount : VK_REMAINING_ARRAY_LAYERS };
		if (batch.full())
			batch.flush(m_commandBuffer);
		batch.image(barrier);
		++m_stats.barriers;
	}
	for (const BufferBarrier& request : buffers) {
		const VKBuffer* buffer = nativeBuffer(m_device, request.buffer);
		if (!buffer) {
			CATALYST_CORE_WARN("barrier: geçersiz BufferHandle.");
			continue;
		}
		const auto textureOnly = [](ResourceState state) {
			return state == ResourceState::ColorAttachment || state == ResourceState::DepthAttachment || state == ResourceState::DepthRead;
		};
		if (request.after == ResourceState::Undefined || textureOnly(request.before) || textureOnly(request.after)) {
			CATALYST_CORE_ERROR("barrier: buffer için geçersiz durum geçişi ({0} -> {1}).", static_cast<int>(request.before), static_cast<int>(request.after));
			continue;
		}
		const Vulkan::StageAccess source = Vulkan::stateStageAccess(request.before, true);
		const Vulkan::StageAccess destination = Vulkan::stateStageAccess(request.after, false);
		VkBufferMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2 };
		barrier.srcStageMask = source.stage;
		barrier.srcAccessMask = source.access;
		barrier.dstStageMask = destination.stage;
		barrier.dstAccessMask = destination.access;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.buffer = buffer->buffer;
		barrier.offset = 0;
		barrier.size = VK_WHOLE_SIZE;
		if (batch.full())
			batch.flush(m_commandBuffer);
		batch.buffer(barrier);
		++m_stats.barriers;
	}
	batch.flush(m_commandBuffer);
}

// --- Kopyalar ---

bool VKCommandList::checkOutsideRendering(const char* command) const {
	if (m_inRendering) {
		CATALYST_CORE_ERROR("{0}: render pass içinde (beginRendering/endRendering arasında) çağrılamaz.", command);
		return false;
	}
	return true;
}

void VKCommandList::fillBuffer(BufferHandle handle, uint64_t offset, uint64_t size, uint32_t value) {
	if (!checkOutsideRendering("fillBuffer"))
		return;
	const Buffer* buffer = Validation::fillBuffer(m_device, handle, offset, size);
	if (!buffer)
		return;
	// Kopyalar gibi kendi bariyerleri: önceki kullanımlar bitsin, yazılan değerler sonraki her komutta görünsün.
	Vulkan::BarrierBatch barriers;
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	barriers.flush(m_commandBuffer);
	vkCmdFillBuffer(m_commandBuffer, static_cast<const VKBuffer&>(*buffer->native).buffer, offset, size ? size : VK_WHOLE_SIZE, value);
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
	barriers.flush(m_commandBuffer);
	++m_stats.copies;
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

namespace {
	// Bölge -> Vulkan kopya bölgesi: dizilerde z/depth katmanlar, 3D texture'da derinlik dilimleri.
	VkBufferImageCopy imageCopyRegion(const VKTexture& texture, uint32_t mipLevel, const TextureRegion& region, uint64_t bufferOffset) {
		const bool volume = texture.dimension == TextureDimension::Texture3D;
		VkBufferImageCopy vkRegion{};
		vkRegion.bufferOffset = bufferOffset;
		vkRegion.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mipLevel, volume ? 0u : region.z, volume ? 1u : region.depth };
		vkRegion.imageOffset = { static_cast<int32_t>(region.x), static_cast<int32_t>(region.y), volume ? static_cast<int32_t>(region.z) : 0 };
		vkRegion.imageExtent = { region.width, region.height, volume ? region.depth : 1u };
		return vkRegion;
	}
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

	const VkBufferImageCopy vkRegion = imageCopyRegion(texture, mipLevel, copy.region, destinationOffset);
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

	const VkBufferImageCopy vkRegion = imageCopyRegion(texture, mipLevel, copy.region, sourceOffset);
	vkCmdCopyBufferToImage(m_commandBuffer, buffer.buffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &vkRegion);

	barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, texture.restingLayout, false, mipLevel, 1);
	barriers.flush(m_commandBuffer);
	++m_stats.copies;
}

// --- Etiketler ve zaman ölçümü ---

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

void VKCommandList::writeTimestamp(uint32_t query) {
	// Önceki bütün komutlar bitince yazılır: aralık = arada kaydedilen işin GPU'daki süresi.
	if (m_timestampPool)
		vkCmdWriteTimestamp2(m_commandBuffer, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, m_timestampPool, query);
}
