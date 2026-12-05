#include "RHI/Vulkan/VKCommon.h"
#include "Core/Log/EngineLog.h"

using namespace Catalyst;
using namespace Catalyst::RHI;

const char* Vulkan::resultString(VkResult result) {
	switch (result) {
	case VK_SUCCESS:                        return "VK_SUCCESS";
	case VK_NOT_READY:                      return "VK_NOT_READY";
	case VK_TIMEOUT:                        return "VK_TIMEOUT";
	case VK_INCOMPLETE:                     return "VK_INCOMPLETE";
	case VK_SUBOPTIMAL_KHR:                 return "VK_SUBOPTIMAL_KHR";
	case VK_ERROR_OUT_OF_HOST_MEMORY:       return "VK_ERROR_OUT_OF_HOST_MEMORY";
	case VK_ERROR_OUT_OF_DEVICE_MEMORY:     return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
	case VK_ERROR_INITIALIZATION_FAILED:    return "VK_ERROR_INITIALIZATION_FAILED";
	case VK_ERROR_DEVICE_LOST:              return "VK_ERROR_DEVICE_LOST";
	case VK_ERROR_MEMORY_MAP_FAILED:        return "VK_ERROR_MEMORY_MAP_FAILED";
	case VK_ERROR_LAYER_NOT_PRESENT:        return "VK_ERROR_LAYER_NOT_PRESENT";
	case VK_ERROR_EXTENSION_NOT_PRESENT:    return "VK_ERROR_EXTENSION_NOT_PRESENT";
	case VK_ERROR_FEATURE_NOT_PRESENT:      return "VK_ERROR_FEATURE_NOT_PRESENT";
	case VK_ERROR_INCOMPATIBLE_DRIVER:      return "VK_ERROR_INCOMPATIBLE_DRIVER";
	case VK_ERROR_TOO_MANY_OBJECTS:         return "VK_ERROR_TOO_MANY_OBJECTS";
	case VK_ERROR_FORMAT_NOT_SUPPORTED:     return "VK_ERROR_FORMAT_NOT_SUPPORTED";
	case VK_ERROR_FRAGMENTED_POOL:          return "VK_ERROR_FRAGMENTED_POOL";
	case VK_ERROR_OUT_OF_POOL_MEMORY:       return "VK_ERROR_OUT_OF_POOL_MEMORY";
	case VK_ERROR_SURFACE_LOST_KHR:         return "VK_ERROR_SURFACE_LOST_KHR";
	case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
	case VK_ERROR_OUT_OF_DATE_KHR:          return "VK_ERROR_OUT_OF_DATE_KHR";
	default:                                return "VkResult (bilinmeyen)";
	}
}

bool Vulkan::check(VkResult result, const char* what) {
	if (result == VK_SUCCESS)
		return true;
	CATALYST_CORE_ERROR("Vulkan: {0} başarısız: {1} ({2})", what, resultString(result), static_cast<int>(result));
	return false;
}

VkFormat Vulkan::toVkFormat(Format format) {
	switch (format) {
	case Format::R8_UNorm:           return VK_FORMAT_R8_UNORM;
	case Format::R8G8_UNorm:         return VK_FORMAT_R8G8_UNORM;
	case Format::R8G8B8A8_UNorm:     return VK_FORMAT_R8G8B8A8_UNORM;
	case Format::R8G8B8A8_SRGB:      return VK_FORMAT_R8G8B8A8_SRGB;
	case Format::B8G8R8A8_UNorm:     return VK_FORMAT_B8G8R8A8_UNORM;
	case Format::B8G8R8A8_SRGB:      return VK_FORMAT_B8G8R8A8_SRGB;
	// Paketli formatlarda bileşen sırası: Vulkan en anlamlı bitten yazar, R en düşük bitlerde (DXGI/GL ile aynı bellek).
	case Format::R10G10B10A2_UNorm:  return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
	case Format::R11G11B10_Float:    return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
	case Format::R16_Float:          return VK_FORMAT_R16_SFLOAT;
	case Format::R16G16_Float:       return VK_FORMAT_R16G16_SFLOAT;
	case Format::R16G16B16A16_Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
	case Format::R32_Float:          return VK_FORMAT_R32_SFLOAT;
	case Format::R32G32_Float:       return VK_FORMAT_R32G32_SFLOAT;
	case Format::R32G32B32_Float:    return VK_FORMAT_R32G32B32_SFLOAT;
	case Format::R32G32B32A32_Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
	case Format::R32_UInt:           return VK_FORMAT_R32_UINT;
	case Format::R32_SInt:           return VK_FORMAT_R32_SINT;
	case Format::D16_UNorm:          return VK_FORMAT_D16_UNORM;
	case Format::D32_Float:          return VK_FORMAT_D32_SFLOAT;
	case Format::D24_UNorm_S8_UInt:  return VK_FORMAT_D24_UNORM_S8_UINT;
	case Format::SwapchainColor:
	case Format::SwapchainDepth:
	case Format::Unknown:            break;
	}
	return VK_FORMAT_UNDEFINED;
}

Format Vulkan::fromVkFormat(VkFormat format) {
	switch (format) {
	case VK_FORMAT_R8G8B8A8_UNORM: return Format::R8G8B8A8_UNorm;
	case VK_FORMAT_R8G8B8A8_SRGB:  return Format::R8G8B8A8_SRGB;
	case VK_FORMAT_B8G8R8A8_UNORM: return Format::B8G8R8A8_UNorm;
	case VK_FORMAT_B8G8R8A8_SRGB:  return Format::B8G8R8A8_SRGB;
	case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return Format::R10G10B10A2_UNorm;
	case VK_FORMAT_D32_SFLOAT:     return Format::D32_Float;
	case VK_FORMAT_D24_UNORM_S8_UINT: return Format::D24_UNorm_S8_UInt;
	default:                       return Format::Unknown;
	}
}

VkFormat Vulkan::toVkVertexFormat(ShaderDataType type) {
	switch (type) {
	case ShaderDataType::Float:  return VK_FORMAT_R32_SFLOAT;
	case ShaderDataType::Float2: return VK_FORMAT_R32G32_SFLOAT;
	case ShaderDataType::Float3: case ShaderDataType::Mat3: return VK_FORMAT_R32G32B32_SFLOAT;		// matrisler sütun başına
	case ShaderDataType::Float4: case ShaderDataType::Mat4: return VK_FORMAT_R32G32B32A32_SFLOAT;
	case ShaderDataType::Int:    return VK_FORMAT_R32_SINT;
	case ShaderDataType::Int2:   return VK_FORMAT_R32G32_SINT;
	case ShaderDataType::Int3:   return VK_FORMAT_R32G32B32_SINT;
	case ShaderDataType::Int4:   return VK_FORMAT_R32G32B32A32_SINT;
	case ShaderDataType::UInt:   return VK_FORMAT_R32_UINT;
	case ShaderDataType::UInt2:  return VK_FORMAT_R32G32_UINT;
	case ShaderDataType::UInt3:  return VK_FORMAT_R32G32B32_UINT;
	case ShaderDataType::UInt4:  return VK_FORMAT_R32G32B32A32_UINT;
	case ShaderDataType::UByte4Norm: return VK_FORMAT_R8G8B8A8_UNORM;
	case ShaderDataType::None:   break;
	}
	return VK_FORMAT_UNDEFINED;
}

VkImageAspectFlags Vulkan::aspectMask(Format format) {
	if (!isDepthFormat(format))
		return VK_IMAGE_ASPECT_COLOR_BIT;
	return hasStencil(format) ? (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) : VK_IMAGE_ASPECT_DEPTH_BIT;
}

VkImageViewType Vulkan::toVkViewType(TextureDimension dimension) {
	switch (dimension) {
	case TextureDimension::Texture2D:        return VK_IMAGE_VIEW_TYPE_2D;
	case TextureDimension::Texture2DArray:   return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
	case TextureDimension::TextureCube:      return VK_IMAGE_VIEW_TYPE_CUBE;
	case TextureDimension::TextureCubeArray: return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
	case TextureDimension::Texture3D:        return VK_IMAGE_VIEW_TYPE_3D;
	}
	return VK_IMAGE_VIEW_TYPE_2D;
}

Vulkan::StageAccess Vulkan::stateStageAccess(ResourceState state, bool source) {
	constexpr VkPipelineStageFlags2 depthTests = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	switch (state) {
	case ResourceState::Undefined:
		// İçerik atılır ama önceki kullanımlar (hangisi olduğu bilinmiyor; ör. render graph havuzundaki bir texture'ı önceki
		// frame yazmış olabilir) bitmiş olmalı. Düzen geçişi de bir yazmadır: önceki yazmalarla sıralanması için (WAW)
		// onlar da kapsanır.
		return { VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, source ? VK_ACCESS_2_MEMORY_WRITE_BIT : VK_ACCESS_2_NONE };
	case ResourceState::ShaderRead:
		return { ShaderStages2, source ? VK_ACCESS_2_NONE
			: (VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT) };
	case ResourceState::StorageReadWrite:
		return { ShaderStages2, source ? VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT
			: (VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) };
	case ResourceState::ColorAttachment:
		return { VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			source ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT) };
	case ResourceState::DepthAttachment:
		return { depthTests, source ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
			: (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT) };
	case ResourceState::DepthRead:
		return { depthTests | ShaderStages2, source ? VK_ACCESS_2_NONE
			: (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT) };
	case ResourceState::CopySource:
		return { VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, source ? VK_ACCESS_2_NONE : VK_ACCESS_2_TRANSFER_READ_BIT };
	case ResourceState::CopyDest:
		return { VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
	case ResourceState::IndirectArgument:
		return { VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, source ? VK_ACCESS_2_NONE : VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT };
	case ResourceState::VertexIndex:
		return { VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, source ? VK_ACCESS_2_NONE
			: (VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT) };
	}
	return { VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
}

Vulkan::StageAccess Vulkan::layoutStageAccess(VkImageLayout layout, bool source) {
	switch (layout) {
	case VK_IMAGE_LAYOUT_UNDEFINED:
		return { VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE };
	case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
		return { ShaderStages2, source ? VK_ACCESS_2_NONE : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT };
	case VK_IMAGE_LAYOUT_GENERAL:
		// Storage texture'lar okunurken de GENERAL'da kalır (bkz. VKTexture::layoutFor).
		return { ShaderStages2, source ? VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT
			: (VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) };
	case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
		// Depth texture'ların örnekleme ve salt okunur attachment düzeni.
		return { VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | ShaderStages2,
			source ? VK_ACCESS_2_NONE : (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT) };
	case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
		return { VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			source ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT) };
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
		return { VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
			source ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
				: (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT) };
	case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
		return { VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, source ? VK_ACCESS_2_NONE : VK_ACCESS_2_TRANSFER_READ_BIT };
	case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
		return { VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
	case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
		return { VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE };
	default:
		return { VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
	}
}

// --- BarrierBatch ---

void Vulkan::BarrierBatch::image(VkImage image, VkImageAspectFlags aspect, VkImageLayout fromLayout, VkImageLayout toLayout, bool discard,
	uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount) {
	const StageAccess src = layoutStageAccess(fromLayout, true);
	const StageAccess dst = layoutStageAccess(toLayout, false);
	VkImageMemoryBarrier2 barrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.srcStageMask = src.stage;
	barrier.srcAccessMask = src.access;
	barrier.dstStageMask = dst.stage;
	barrier.dstAccessMask = dst.access;
	barrier.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : fromLayout;
	barrier.newLayout = toLayout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange = { aspect, baseMip, mipCount, baseLayer, layerCount };
	push(barrier);
}

void Vulkan::BarrierBatch::push(const VkImageMemoryBarrier2& barrier) {
	if (m_imageCount == ImageCapacity) {
		CATALYST_CORE_ERROR("Vulkan: bariyer grubu doldu ({0}).", ImageCapacity);
		return;
	}
	m_images[m_imageCount++] = barrier;
}

void Vulkan::BarrierBatch::buffer(const VkBufferMemoryBarrier2& barrier) {
	if (m_bufferCount == BufferCapacity) {
		CATALYST_CORE_ERROR("Vulkan: buffer bariyer grubu doldu ({0}).", BufferCapacity);
		return;
	}
	m_buffers[m_bufferCount++] = barrier;
}

void Vulkan::BarrierBatch::memory(VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
	if (!m_hasMemory) {
		m_memory = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
		m_hasMemory = true;
	}
	m_memory.srcStageMask |= srcStage;
	m_memory.srcAccessMask |= srcAccess;
	m_memory.dstStageMask |= dstStage;
	m_memory.dstAccessMask |= dstAccess;
}

void Vulkan::BarrierBatch::flush(VkCommandBuffer commandBuffer) {
	if (empty())
		return;
	VkDependencyInfo dependency{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	dependency.memoryBarrierCount = m_hasMemory ? 1u : 0u;
	dependency.pMemoryBarriers = m_hasMemory ? &m_memory : nullptr;
	dependency.imageMemoryBarrierCount = m_imageCount;
	dependency.pImageMemoryBarriers = m_images;
	dependency.bufferMemoryBarrierCount = m_bufferCount;
	dependency.pBufferMemoryBarriers = m_buffers;
	vkCmdPipelineBarrier2(commandBuffer, &dependency);
	m_imageCount = 0;
	m_bufferCount = 0;
	m_hasMemory = false;
}
