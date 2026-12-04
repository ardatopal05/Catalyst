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

	// Düzen (layout) takibi: frame dışında ve pass'ler arasında her texture kendi "dinlenme" düzenindedir
	// (getRestingState'in düzeni). beginRendering ve kopyalar geçici olarak başka düzene alıp geri getirir; render
	// graph ve compute işleri CommandList::barrier ile durumları açıkça geçirir.
	struct VKTexture final : NativeTexture {
		VkDevice device = VK_NULL_HANDLE;
		VmaAllocator allocator = VK_NULL_HANDLE;
		VkImage image = VK_NULL_HANDLE;
		VmaAllocation allocation = VK_NULL_HANDLE;
		VkImageView view = VK_NULL_HANDLE;	// örnekleme: texture'ın kendi şekli, bütün mip ve katmanlar (depth'te yalnızca depth yönü)
		VkFormat format = VK_FORMAT_UNDEFINED;
		Format rhiFormat = Format::Unknown;
		VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
		TextureDimension dimension = TextureDimension::Texture2D;
		uint32_t width = 0, height = 0, depth = 1, mipLevels = 1, arrayLayers = 1;
		bool storage = false;	// TextureUsage::Storage
		VkImageLayout restingLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		VkFilter mipFilter = VK_FILTER_LINEAR;	// mip üretiminde (vkCmdBlitImage)
		bool canBlit = true;

		// Kaynak durumunun bu texture'daki düzeni. Storage texture'lar okunurken de GENERAL'da kalır (yazma/okuma arası
		// yalnızca bellek bariyeri); depth texture'lar örneklenirken READ_ONLY_OPTIMAL'dadır (salt okunur depth
		// attachment'la aynı düzen: aynı pass'te hem test edilip hem örneklenebilir).
		VkImageLayout layoutFor(ResourceState state) const;
		VkImageLayout sampledLayout() const { return layoutFor(ResourceState::ShaderRead); }

		// Alt kaynak görünümü: ilk istekte oluşturulur, texture yaşadıkça önbellekte kalır.
		VkImageView getView(VkImageViewType type, VkImageAspectFlags viewAspect, uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer,
			uint32_t layerCount) const;
		// Render target görünümü: tek mip, tek katman.
		VkImageView getAttachmentView(uint32_t mipLevel, uint32_t layer) const {
			return getView(VK_IMAGE_VIEW_TYPE_2D, aspect, mipLevel, 1, layer, 1);
		}

		~VKTexture() override;
	private:
		struct CachedView {
			VkImageViewType type;
			VkImageAspectFlags aspect;
			uint32_t baseMip, mipCount, baseLayer, layerCount;
			VkImageView view;
		};
		mutable std::vector<CachedView> m_views;
	};

	struct VKSampler final : NativeSampler {
		VkDevice device = VK_NULL_HANDLE;
		VkSampler sampler = VK_NULL_HANDLE;
		~VKSampler() override {
			if (sampler)
				vkDestroySampler(device, sampler, nullptr);
		}
	};

	// Shader reflection'ından üretilen descriptor set layout'u. Aynı bağlama kümesine (tip, texture şekli, RWTexture
	// formatı dahil) sahip set'ler aynı layout'u paylaşır (backend'in önbelleğinde, backend yaşadıkça geçerli).
	struct VKSetLayout {
		struct Binding {
			VkDescriptorSetLayoutBinding layout{};
			TextureDimension dimension = TextureDimension::Texture2D;	// texture'larda shader'daki şekil
			Format format = Format::Unknown;							// RWTexture'larda shader'daki format
		};
		VkDescriptorSetLayout layout = VK_NULL_HANDLE;
		std::vector<Binding> bindings;	// binding numarasına göre sıralı (SpirvBindingShift'li)
		VkDescriptorSet fallbackSet = VK_NULL_HANDLE;	// shader'ın kullandığı ama bağlanmamış set için (ilk ihtiyaçta)
		VkDescriptorPool fallbackPool = VK_NULL_HANDLE;
		bool fallbackFailed = false;	// boş kaynaklarla doldurulamadı (shader'ın yazdığı kaynak var): çağrılar atlanır
	};

	// Grafik ve compute pipeline'larının kaynak düzeni (komut listesinde set'leri bağlarken).
	struct VKPipelineLayout {
		VkPipelineLayout layout = VK_NULL_HANDLE;	// backend'in önbelleğinde
		std::array<const VKSetLayout*, MaxResourceSets> setLayouts{};
		uint32_t usedSets = 0;	// bit maskesi: shader'ın kaynak kullandığı set'ler
	};

	struct VKShader final : NativeShader {
		VkDevice device = VK_NULL_HANDLE;
		VkShaderModule vertex = VK_NULL_HANDLE;
		VkShaderModule fragment = VK_NULL_HANDLE;
		VkShaderModule compute = VK_NULL_HANDLE;
		std::string vertexEntry, fragmentEntry, computeEntry;
		VKPipelineLayout resources;
		~VKShader() override {
			if (vertex)
				vkDestroyShaderModule(device, vertex, nullptr);
			if (fragment)
				vkDestroyShaderModule(device, fragment, nullptr);
			if (compute)
				vkDestroyShaderModule(device, compute, nullptr);
		}
	};

	struct VKPipeline final : NativePipeline {
		VkDevice device = VK_NULL_HANDLE;
		VkPipeline pipeline = VK_NULL_HANDLE;
		VKPipelineLayout resources;
		uint32_t vertexBindingCount = 0;
		PrimitiveTopology topology = PrimitiveTopology::TriangleList;
		bool depthWrite = false;	// dinamik durum (bkz. VKCommandList::prepareDraw)
		~VKPipeline() override {
			if (pipeline)
				vkDestroyPipeline(device, pipeline, nullptr);
		}
	};

	struct VKComputePipeline final : NativeComputePipeline {
		VkDevice device = VK_NULL_HANDLE;
		VkPipeline pipeline = VK_NULL_HANDLE;
		VKPipelineLayout resources;
		~VKComputePipeline() override {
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
			VkDescriptorSet set = VK_NULL_HANDLE;	// null: bu layout için yazılamadı (hata bir kez log'lanır, çağrılar atlanır)
			VkDescriptorPool pool = VK_NULL_HANDLE;
		};
		mutable std::vector<Entry> sets;
		~VKResourceSet() override;
	};
}
