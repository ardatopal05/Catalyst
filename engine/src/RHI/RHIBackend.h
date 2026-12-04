#pragma once
// RHI'nin iç detayı: her grafik API'sinin uyguladığı arayüz. Kullanıcı kodu Device'ı kullanır, bunu görmez.
#include "RHI/GraphicsAPI.h"
#include "RHI/RHIResources.h"

#include <memory>
#include <span>
#include <vector>

namespace Catalyst { class Window; }

namespace Catalyst::RHI {
	class CommandList;
	class Device;

	class Backend {
	public:
		virtual ~Backend() = default;

		virtual GraphicsAPI getAPI() const = 0;
		virtual const DeviceInfo& getInfo() const = 0;
		virtual ShaderTarget getShaderTarget() const = 0;
		virtual Format getSwapchainFormat() const = 0;
		virtual Format getSwapchainDepthFormat() const = 0;

		// Kaynaklar. Başarısızlıkta nullptr döner ve hatayı log'lar.
		virtual std::unique_ptr<NativeBuffer> createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) = 0;
		virtual void updateBuffer(NativeBuffer& buffer, uint64_t offset, std::span<const std::byte> data) = 0;
		// Yalnızca MemoryType::Readback. Aralık denetlenmiştir; GPU'nun yazmayı bitirdiğini çağıran garanti eder.
		virtual void readBuffer(const NativeBuffer& buffer, uint64_t offset, std::span<std::byte> destination) = 0;
		// desc.mipLevels çözülmüştür (>= 1). mip0Data boş değilse yüklenir ve diğer mip seviyeleri ondan üretilir.
		virtual std::unique_ptr<NativeTexture> createTexture(const TextureDesc& desc, std::span<const std::byte> mip0Data) = 0;
		// region çözülmüştür (genişlik/yükseklik > 0, sınırlar içinde); data sıkı paketlenmiş satırlardır.
		virtual void updateTexture(NativeTexture& texture, const TextureDesc& desc, uint32_t mipLevel, const TextureRegion& region,
			std::span<const std::byte> data) = 0;
		virtual std::unique_ptr<NativeSampler> createSampler(const SamplerDesc& desc) = 0;
		virtual std::unique_ptr<NativeShader> createShader(const ShaderDesc& desc, const CompiledShader& compiled) = 0;
		virtual std::unique_ptr<NativePipeline> createGraphicsPipeline(const GraphicsPipelineDesc& desc, const NativeShader& shader) = 0;
		virtual std::unique_ptr<NativeComputePipeline> createComputePipeline(const ComputePipelineDesc& desc, const NativeShader& shader) = 0;
		virtual std::unique_ptr<NativeResourceSet> createResourceSet(const ResourceSetDesc& desc) = 0;

		// frameSlot: [0, MaxFramesInFlight) arasında dönen frame yuvası (Device::getFrameIndex). Dönmeden önce bu yuvanın
		// önceki frame'inin GPU'da bitmesi beklenir.
		virtual CommandList& beginFrame(uint32_t frameSlot) = 0;
		// Kaydedilen komutları gönderir ve swapchain'i sunar (present).
		virtual void endFrame() = 0;
		// GPU'nun bütün işi bitirmesini bekler; frame dışındaysa bekleyen yüklemeler önce gönderilir.
		virtual void waitIdle() = 0;

		virtual void setVSync(bool enabled) = 0;
		virtual void resizeSwapchain(uint32_t width, uint32_t height) = 0;

		// Son tamamlanan frame'in GPU zaman aralıkları (desteklenmiyorsa boş).
		virtual const std::vector<GpuTiming>& getGpuTimings() const = 0;
	};

	// Backend fabrikaları (her backend kendi .cpp'sinde tanımlar).
	void applyOpenGLWindowHints();
	std::unique_ptr<Backend> createOpenGLBackend(Device& device, Window& window);

	void applyVulkanWindowHints();
	// Vulkan yükleyicisi (vulkan-1.dll) var ve en az Vulkan 1.3 destekliyor mu? (Uygun bir GPU'yu garanti etmez.)
	bool isVulkanAvailable();
	std::unique_ptr<Backend> createVulkanBackend(Device& device, Window& window);
}
