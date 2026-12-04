#pragma once
// Vulkan backend'inin ortak başlığı: volk (fonksiyon yükleyici), VMA (bellek ayırıcı) ve küçük yardımcılar.
// Yalnızca RHI/Vulkan altındaki dosyalar include eder; motorun geri kalanı Vulkan tiplerini görmez.
// VK_NO_PROTOTYPES ve VK_USE_PLATFORM_WIN32_KHR engine projesinde tanımlıdır (volk.c de aynı ayarlarla derlenir).
#include "RHI/RHITypes.h"

#include <volk/volk.h>

// VMA ayarları (VKMemoryAllocator.cpp'deki implementasyonla aynı olmalı): Vulkan başlıkları volk'tan gelir
// (aksi halde VMA <vulkan/vulkan.h> üzerinden windows.h'ı min/max makrolarıyla çeker); Win32 dış bellek kullanılmıyor.
#define VMA_VULKAN_HEADERS_ALREADY_INCLUDED
#define VMA_EXTERNAL_MEMORY_WIN32 0
#include <vma/vk_mem_alloc.h>

namespace Catalyst::RHI::Vulkan {

	const char* resultString(VkResult result);

	// Başarısızsa hatayı log'lar ve false döner.
	bool check(VkResult result, const char* what);

	// Format::Unknown -> VK_FORMAT_UNDEFINED. Yer tutucular (SwapchainColor/Depth) buraya gelmez.
	VkFormat toVkFormat(Format format);
	// Swapchain formatının RHI karşılığı (desteklenmeyen format: Unknown).
	Format fromVkFormat(VkFormat format);
	VkFormat toVkVertexFormat(ShaderDataType type);

	VkImageAspectFlags aspectMask(Format format);
	VkImageViewType toVkViewType(TextureDimension dimension);

	// Descriptor set layout'larında ve push constant aralığında her zaman bütün aşamalar: aynı kaynak kümesini kullanan
	// grafik ve compute shader'ları layout'u paylaşır.
	constexpr VkShaderStageFlags AllShaderStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
	constexpr VkPipelineStageFlags2 ShaderStages2 =
		VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

	// Bir görüntü düzeni (layout) için pipeline aşaması ve erişim türü (synchronization2). source: bariyerin ilk
	// kapsamı mı? Salt okunur düzenlerin ilk kapsamında erişim yoktur (yalnızca yürütme bağımlılığı gerekir).
	struct StageAccess {
		VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE;
		VkAccessFlags2 access = VK_ACCESS_2_NONE;
	};
	StageAccess layoutStageAccess(VkImageLayout layout, bool source);
	// Bir kaynak durumunun (CommandList::barrier) aşaması ve erişimi.
	StageAccess stateStageAccess(ResourceState state, bool source);

	// Bariyer biriktirici: kaydı tek bir vkCmdPipelineBarrier2 çağrısında gönderir. Doluysa (full) önce flush edilmeli.
	class BarrierBatch {
	public:
		// fromLayout: senkronizasyonun dayandığı düzen. discard: içerik korunmaz (eski düzen UNDEFINED verilir).
		void image(VkImage image, VkImageAspectFlags aspect, VkImageLayout fromLayout, VkImageLayout toLayout, bool discard = false,
			uint32_t baseMip = 0, uint32_t mipCount = VK_REMAINING_MIP_LEVELS, uint32_t baseLayer = 0, uint32_t layerCount = VK_REMAINING_ARRAY_LAYERS);
		void image(const VkImageMemoryBarrier2& barrier) { push(barrier); }
		void buffer(const VkBufferMemoryBarrier2& barrier);
		void memory(VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess);
		void flush(VkCommandBuffer commandBuffer);
		bool empty() const { return m_imageCount == 0 && m_bufferCount == 0 && !m_hasMemory; }
		bool full() const { return m_imageCount == ImageCapacity || m_bufferCount == BufferCapacity; }
	private:
		void push(const VkImageMemoryBarrier2& barrier);

		static constexpr uint32_t ImageCapacity = 32;
		static constexpr uint32_t BufferCapacity = 16;
		VkImageMemoryBarrier2 m_images[ImageCapacity];		// yalnızca [0, m_imageCount) geçerli
		VkBufferMemoryBarrier2 m_buffers[BufferCapacity];
		uint32_t m_imageCount = 0;
		uint32_t m_bufferCount = 0;
		VkMemoryBarrier2 m_memory{};
		bool m_hasMemory = false;
	};
}
