#pragma once
#include "RHI/RHIBackend.h"
#include "RHI/Vulkan/VKCommandList.h"
#include "RHI/Vulkan/VKCommon.h"
#include "RHI/Vulkan/VKResources.h"
#include "RHI/Vulkan/VKSwapchain.h"

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace Catalyst::RHI {

	// Vulkan 1.3 backend'i: dynamic rendering + synchronization2, VMA ile bellek, volk ile fonksiyon yükleme.
	//
	// Frame modeli: frame yuvası (Device::getFrameIndex) başına bir komut havuzu, ana komut tamponu, yükleme komut
	// tamponu, fence ve "görüntü alındı" semaforu. Yüklemeler (GPUOnly buffer'lar, texture'lar, mip üretimi) yuvanın
	// yükleme tamponuna kaydedilir ve aynı submit'te ana tampondan önce çalışır; frame dışında yapılanlar (ör. cihaz
	// yeniden kurulurken) bir sonraki frame'in yuvasına gider.
	class VKBackend final : public Backend {
	public:
		VKBackend(Device& device, Window& window);
		~VKBackend() override;

		bool isValid() const { return m_valid; }

		GraphicsAPI getAPI() const override { return GraphicsAPI::Vulkan; }
		const DeviceInfo& getInfo() const override { return m_info; }
		ShaderTarget getShaderTarget() const override { return ShaderTarget::SPIRV; }
		Format getSwapchainFormat() const override { return m_swapchainFormat; }
		Format getSwapchainDepthFormat() const override { return Format::D32_Float; }

		std::unique_ptr<NativeBuffer> createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) override;
		void updateBuffer(NativeBuffer& buffer, uint64_t offset, std::span<const std::byte> data) override;
		void readBuffer(const NativeBuffer& buffer, uint64_t offset, std::span<std::byte> destination) override;
		std::unique_ptr<NativeTexture> createTexture(const TextureDesc& desc, std::span<const std::byte> mip0Data) override;
		void updateTexture(NativeTexture& texture, const TextureDesc& desc, uint32_t mipLevel, const TextureRegion& region,
			std::span<const std::byte> data) override;
		std::unique_ptr<NativeSampler> createSampler(const SamplerDesc& desc) override;
		std::unique_ptr<NativeShader> createShader(const ShaderDesc& desc, const CompiledShader& compiled) override;
		std::unique_ptr<NativePipeline> createGraphicsPipeline(const GraphicsPipelineDesc& desc, const NativeShader& shader) override;
		std::unique_ptr<NativeComputePipeline> createComputePipeline(const ComputePipelineDesc& desc, const NativeShader& shader) override;
		std::unique_ptr<NativeResourceSet> createResourceSet(const ResourceSetDesc& desc) override;

		CommandList& beginFrame(uint32_t frameSlot) override;
		void endFrame() override;
		void waitIdle() override;
		void setVSync(bool enabled) override;
		void resizeSwapchain(uint32_t width, uint32_t height) override;
		const std::vector<GpuTiming>& getGpuTimings() const override { return m_gpuTimings; }

		// --- VKCommandList ve native nesneler için ---
		VkDevice getDevice() const { return m_device; }
		const VkPhysicalDeviceLimits& getLimits() const { return m_limits; }
		bool hasDebugUtils() const { return m_debugUtils; }
		bool hasMultiDrawIndirect() const { return m_multiDrawIndirect; }
		void setObjectName(VkObjectType type, uint64_t handle, const std::string& name) const;

		// Bu frame'de alınmış bir swapchain görüntüsü var mı? (Pencere küçültülmüşken ya da swapchain kurulamadıysa yok.)
		bool hasSwapchainImage() const { return m_imageAcquired; }
		VkImage getSwapchainImage() const { return m_swapchain.getImage(m_imageIndex); }
		VkImageView getSwapchainImageView() const { return m_swapchain.getView(m_imageIndex); }
		VkExtent2D getSwapchainExtent() const { return m_swapchain.getExtent(); }
		// Alınan görüntünün bu frame'deki düzeni (alındığında UNDEFINED).
		VkImageLayout& swapchainImageLayout() { return m_swapchainImageLayout; }
		const VKTexture* getSwapchainDepth() const { return m_swapchainDepth.get(); }

		// ResourceSet'in verilen layout için descriptor set'i (ilk kullanımda ayrılır ve yazılır).
		VkDescriptorSet getDescriptorSet(const VKResourceSet& resourceSet, const VKSetLayout& layout);
		// Shader'ın kullandığı ama hiç bağlanmamış set'ler için boş kaynaklarla dolu set (+ bir kez uyarı).
		VkDescriptorSet getFallbackDescriptorSet(const VKSetLayout& layout);
		void freeDescriptorSets(const VKResourceSet& resourceSet);
	private:
		struct StagingChunk {
			VkBuffer buffer = VK_NULL_HANDLE;
			VmaAllocation allocation = VK_NULL_HANDLE;
			std::byte* mapped = nullptr;
			uint64_t size = 0;
			uint64_t used = 0;
		};
		struct StagingAllocation {
			VkBuffer buffer = VK_NULL_HANDLE;
			uint64_t offset = 0;
			std::byte* cpu = nullptr;
		};
		struct FrameResources {
			VkCommandPool commandPool = VK_NULL_HANDLE;
			VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
			VkCommandBuffer uploadCommandBuffer = VK_NULL_HANDLE;
			VkFence fence = VK_NULL_HANDLE;				// işaretli oluşturulur
			VkSemaphore imageAvailable = VK_NULL_HANDLE;
			std::vector<StagingChunk> staging;
			std::vector<std::unique_ptr<VKTexture>> retiredTextures;	// backend'in kendi texture'ları (swapchain depth)
			// GPU zaman ölçümü: frame'in zaman damgaları ve aralıkları (fence beklenince okunur).
			VkQueryPool timestampPool = VK_NULL_HANDLE;
			std::vector<GpuTimerZone> timerZones;
			uint32_t timerQueries = 0;
			bool timersPending = false;	// frame gönderildi, sonuçları henüz okunmadı
			bool prepared = false;			// fence beklendi, havuz sıfırlandı: bu yuvaya kayıt yapılabilir
			bool uploadsRecording = false;	// yükleme tamponu açık (en az bir yükleme var)
			// Bu yükleme tamponunda kopyayla yazılan buffer'lar: aynı buffer'a ikinci kopyadan önce bariyer gerekir
			// (yoksa iki yazım sırasız: senkronizasyon doğrulaması WRITE_AFTER_WRITE der).
			std::unordered_set<VkBuffer> uploadedBuffers;
		};

		bool createInstance();
		bool createSurface(Window& window);
		bool selectPhysicalDevice();
		bool createLogicalDevice();
		bool createAllocator();
		bool createFrameResources();
		void loadPipelineCache();
		void savePipelineCache();
		bool createDefaultResources();
		bool recreateSwapchain();

		// Yüklemeler
		uint32_t uploadSlot() const;
		void prepareFrame(uint32_t slot);
		VkCommandBuffer getUploadCommandBuffer();
		StagingAllocation allocateStaging(uint64_t size, uint64_t alignment);
		void finishUploadCommands(FrameResources& frame);
		void flushPendingUploads();
		void destroyStagingChunk(StagingChunk& chunk);
		void uploadTextureRegion(VKTexture& texture, uint32_t mipLevel, const TextureRegion& region, std::span<const std::byte> data,
			bool discardContents);
		void generateMips(VkCommandBuffer commandBuffer, VKTexture& texture);
		std::unique_ptr<VKTexture> createImage(const TextureDesc& desc);
		void resolveTimestamps(FrameResources& frame);

		// Descriptor'lar
		const VKSetLayout* getSetLayout(std::vector<VKSetLayout::Binding> bindings);
		VkPipelineLayout getPipelineLayout(const std::array<const VKSetLayout*, MaxResourceSets>& setLayouts);
		bool allocateDescriptorSet(VkDescriptorSetLayout layout, VkDescriptorSet& set, VkDescriptorPool& pool);
		// false: shader'ın yazdığı (uN) bir kaynak bağlı değil ya da uyumsuz; set kullanılamaz.
		bool writeDescriptorSet(VkDescriptorSet set, const VKSetLayout& layout, const ResourceSetDesc* desc);
		// Bağlanmamış texture'ın yerine, shader'daki şekle uygun boş görünüm.
		VkImageView getFallbackView(TextureDimension dimension) const;

		Device& m_rhiDevice;
		bool m_valid = false;
		DeviceInfo m_info;

		VkInstance m_instance = VK_NULL_HANDLE;
		VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
		VkSurfaceKHR m_surface = VK_NULL_HANDLE;
		VkPhysicalDevice m_physicalDevice = VK_NULL_HANDLE;
		VkPhysicalDeviceProperties m_properties{};
		VkPhysicalDeviceLimits m_limits{};
		VkDevice m_device = VK_NULL_HANDLE;
		VkQueue m_queue = VK_NULL_HANDLE;
		uint32_t m_queueFamily = 0;
		VmaAllocator m_allocator = VK_NULL_HANDLE;
		bool m_debugUtils = false;
		bool m_validation = false;
		bool m_fillModeNonSolid = false;
		bool m_samplerAnisotropy = false;
		bool m_scalarBlockLayout = false;
		bool m_depthClamp = false;
		bool m_depthBiasClamp = false;
		bool m_imageCubeArray = false;
		bool m_multiDrawIndirect = false;
		bool m_vertexStores = false;	// vertex shader'da RWTexture/RWStructuredBuffer
		bool m_fragmentStores = false;	// pixel shader'da RWTexture/RWStructuredBuffer

		// GPU zaman ölçümü (kuyruk ailesi zaman damgası destekliyorsa)
		uint32_t m_timestampValidBits = 0;
		double m_timestampPeriod = 1.0;	// ns / tik
		std::vector<GpuTiming> m_gpuTimings;

		VKSwapchain m_swapchain;
		Format m_swapchainFormat = Format::B8G8R8A8_UNorm;
		std::unique_ptr<VKTexture> m_swapchainDepth;
		uint32_t m_requestedWidth = 0, m_requestedHeight = 0;
		bool m_vsync = true;
		bool m_swapchainDirty = true;
		bool m_imageAcquired = false;
		uint32_t m_imageIndex = 0;
		VkImageLayout m_swapchainImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		std::array<FrameResources, MaxFramesInFlight> m_frames;
		uint32_t m_frameSlot = 0;
		bool m_inFrame = false;
		std::unique_ptr<VKCommandList> m_commandList;

		VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;
		std::filesystem::path m_pipelineCachePath;
		uint32_t m_pipelinesCreated = 0;
		double m_pipelineCreateMs = 0.0;	// vkCreateGraphicsPipelines'ta geçen toplam süre (önbelleğin etkisi)

		std::map<std::vector<uint64_t>, std::unique_ptr<VKSetLayout>> m_setLayouts;
		std::map<std::array<VkDescriptorSetLayout, MaxResourceSets>, VkPipelineLayout> m_pipelineLayouts;
		std::vector<VkDescriptorPool> m_descriptorPools;

		// Boş kaynaklar: bağlanmamış ya da silinmiş kaynakların yerine (GL'de bağlanmamış birim siyah/sıfır okur).
		std::unique_ptr<VKTexture> m_fallbackTexture;	// 2D ve 2D dizi
		std::unique_ptr<VKTexture> m_fallbackCube;		// küp ve küp dizisi
		std::unique_ptr<VKTexture> m_fallback3D;
		std::unique_ptr<VKBuffer> m_fallbackUniformBuffer;
		std::unique_ptr<VKBuffer> m_fallbackStorageBuffer;	// StructuredBuffer (tN)
		VkSampler m_fallbackSampler = VK_NULL_HANDLE;
	};
}
