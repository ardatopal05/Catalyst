#pragma once
// Vulkan backend'inin iç nesneleri. Yalnızca RHI/Vulkan altındaki dosyalar include eder.
//
// Nesneler Device'ın ertelenmiş silme kuyruğundan geçerek yıkılır: yıkıcı çalıştığında GPU nesneyi kullanan son
// frame'i bitirmiştir, Vulkan nesnesi hemen yok edilebilir.
#include "RHI/RHIResources.h"
#include "RHI/Vulkan/VKCommon.h"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace Catalyst::RHI {
	class VKBackend;

	struct VKBuffer final : NativeBuffer {
		VmaAllocator allocator = VK_NULL_HANDLE;
		VkBuffer buffer = VK_NULL_HANDLE;
		VmaAllocation allocation = VK_NULL_HANDLE;
		std::byte* mapped = nullptr;	// Upload / Readback: kalıcı eşlenmiş
		uint64_t size = 0;
		MemoryType memory = MemoryType::GPUOnly;
		~VKBuffer() override {
			if (buffer)
				vmaDestroyBuffer(allocator, buffer, allocation);
		}
	};

	// Düzen (layout) takibi, basit sürüm: frame dışında ve render pass'ler arasında her texture kendi "dinlenme"
	// düzenindedir (örneklenebiliyorsa SHADER_READ_ONLY, değilse attachment düzeni). Oluşturulunca yükleme komutlarında
	// bu düzene geçirilir; render pass ve kopyalar geçici olarak başka düzene alıp geri getirir. Faz 10'daki render
	// graph geçişleri kendisi planlayacak.
	struct VKTexture final : NativeTexture {
		VkDevice device = VK_NULL_HANDLE;
		VmaAllocator allocator = VK_NULL_HANDLE;
		VkImage image = VK_NULL_HANDLE;
		VmaAllocation allocation = VK_NULL_HANDLE;
		VkImageView view = VK_NULL_HANDLE;				// örnekleme: bütün mip'ler (depth'te yalnızca depth yönü)
		VkImageView attachmentView = VK_NULL_HANDLE;	// render target: mip 0 (view ile aynıysa ayrıca yok edilmez)
		VkFormat format = VK_FORMAT_UNDEFINED;
		Format rhiFormat = Format::Unknown;
		VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
		uint32_t width = 0, height = 0, mipLevels = 1;
		VkImageLayout restingLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		VkImageLayout attachmentLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		VkFilter mipFilter = VK_FILTER_LINEAR;	// mip üretiminde (vkCmdBlitImage)
		bool canBlit = true;
		~VKTexture() override {
			if (attachmentView && attachmentView != view)
				vkDestroyImageView(device, attachmentView, nullptr);
			if (view)
				vkDestroyImageView(device, view, nullptr);
			if (image)
				vmaDestroyImage(allocator, image, allocation);
		}
	};

	struct VKSampler final : NativeSampler {
		VkDevice device = VK_NULL_HANDLE;
		VkSampler sampler = VK_NULL_HANDLE;
		~VKSampler() override {
			if (sampler)
				vkDestroySampler(device, sampler, nullptr);
		}
	};

	// Shader reflection'ından üretilen descriptor set layout'u. Aynı bağlama kümesine sahip set'ler aynı layout'u
	// paylaşır (backend'in önbelleğinde, backend yaşadıkça geçerli).
	struct VKSetLayout {
		VkDescriptorSetLayout layout = VK_NULL_HANDLE;
		std::vector<VkDescriptorSetLayoutBinding> bindings;	// binding numarasına göre sıralı (SpirvBindingShift'li)
		VkDescriptorSet fallbackSet = VK_NULL_HANDLE;		// shader'ın kullandığı ama bağlanmamış set için (ilk ihtiyaçta)
		VkDescriptorPool fallbackPool = VK_NULL_HANDLE;
	};

	struct VKShader final : NativeShader {
		VkDevice device = VK_NULL_HANDLE;
		VkShaderModule vertex = VK_NULL_HANDLE;
		VkShaderModule fragment = VK_NULL_HANDLE;
		std::string vertexEntry, fragmentEntry;
		VkPipelineLayout layout = VK_NULL_HANDLE;			// backend'in önbelleğinde
		std::array<const VKSetLayout*, MaxResourceSets> setLayouts{};
		uint32_t usedSets = 0;	// bit maskesi: shader'ın kaynak kullandığı set'ler
		~VKShader() override {
			if (vertex)
				vkDestroyShaderModule(device, vertex, nullptr);
			if (fragment)
				vkDestroyShaderModule(device, fragment, nullptr);
		}
	};

	struct VKPipeline final : NativePipeline {
		VkDevice device = VK_NULL_HANDLE;
		VkPipeline pipeline = VK_NULL_HANDLE;
		VkPipelineLayout layout = VK_NULL_HANDLE;
		std::array<const VKSetLayout*, MaxResourceSets> setLayouts{};
		uint32_t usedSets = 0;
		uint32_t vertexBindingCount = 0;
		PrimitiveTopology topology = PrimitiveTopology::TriangleList;
		~VKPipeline() override {
			if (pipeline)
				vkDestroyPipeline(device, pipeline, nullptr);
		}
	};

	// Vulkan'da descriptor set, layout'una bağlıdır; RHI'de ise ResourceSet pipeline'dan bağımsız oluşturulur.
	// Bu yüzden descriptor set'ler ilk bağlandıkları layout için tembel (lazy) ayrılır ve yazılır; aynı layout'u
	// kullanan pipeline'lar aynı descriptor set'i paylaşır.
	struct VKResourceSet final : NativeResourceSet {
		VKBackend* backend = nullptr;
		ResourceSetDesc desc;
		struct Entry {
			const VKSetLayout* layout = nullptr;
			VkDescriptorSet set = VK_NULL_HANDLE;
			VkDescriptorPool pool = VK_NULL_HANDLE;
		};
		mutable std::vector<Entry> sets;
		~VKResourceSet() override;
	};
}
