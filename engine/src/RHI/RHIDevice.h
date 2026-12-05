#pragma once
#include "Core/Base.h"
#include "Core/ResourcePool.h"
#include "RHI/CommandList.h"
#include "RHI/GraphicsAPI.h"
#include "RHI/RHITypes.h"
#include "Platform/FileWatcher.h"
#include "RHI/ShaderCompiler.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <span>
#include <type_traits>
#include <vector>

namespace Catalyst { class Window; }

namespace Catalyst::RHI {
	class Backend;
	class CommandList;
	struct NativeObject;

	// GPU'nun API'den bağımsız ön yüzü: bütün kaynakların fabrikası ve sahibi, frame'lerin yöneticisi.
	//
	// Kaynaklar handle ile döner. Handle'lar backend'den bağımsızdır: cihaz yeniden oluşturulduğunda
	// (releaseBackend + attachBackend: grafik API değişimi ya da cihaz kaybı) her kaynak desc'inden
	// yeniden kurulur ve handle'lar geçerli kalır (roadmap ilke 11, 2.2, 2.7).
	class CATALYST_API Device {
	public:
		// Pencere oluşturulmadan ÖNCE çağrılır: API'ye özel pencere ayarları (ör. OpenGL sürümü/profili).
		static void applyWindowHints(GraphicsAPI api);
		static bool isSupported(GraphicsAPI api);

		Device(GraphicsAPI api, Window& window);
		~Device();
		Device(const Device&) = delete;
		Device& operator=(const Device&) = delete;

		bool isValid() const { return m_backend != nullptr; }
		GraphicsAPI getAPI() const { return m_api; }
		// Cihaz her kurulduğunda (ilk kez ve API değişince) artar. GPU'da üretilen içerikler (compute ile yazılan
		// texture'lar) yeniden kurulunca kaybolur: sahipleri bu sayı değişince yeniden üretir.
		uint32_t getBackendGeneration() const { return m_backendGeneration; }
		const DeviceInfo& getInfo() const;
		// O anki backend'in swapchain formatları (API'ye göre değişir). Pipeline desc'lerinde bunların yerine
		// Format::SwapchainColor / Format::SwapchainDepth kullan: API değişince pipeline doğru formatla yeniden kurulur.
		Format getSwapchainFormat() const;
		Format getSwapchainDepthFormat() const;

		// --- Buffer ---
		BufferHandle createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData = {});
		template<typename T>
		BufferHandle createBuffer(const BufferDesc& desc, std::span<const T> initialData) { return createBuffer(desc, std::as_bytes(initialData)); }
		void updateBuffer(BufferHandle buffer, std::span<const std::byte> data, uint64_t offset = 0);
		// Tek bir değer (ör. bir uniform struct'ı). Konteynerler (std::vector) buraya düşmez: trivially copyable değiller,
		// span sürümü seçilir. (Kısıt olmasaydı vektörün içeriği yerine vektör nesnesinin kendisi yazılırdı.)
		template<typename T>
			requires std::is_trivially_copyable_v<T>
		void updateBuffer(BufferHandle buffer, const T& value, uint64_t offset = 0) { updateBuffer(buffer, std::as_bytes(std::span<const T>(&value, 1)), offset); }
		// Yalnızca MemoryType::Readback buffer'lar: GPU'nun yazdığı veriyi okur (ör. CommandList::copyTextureToBuffer).
		// Yazan frame GPU'da bitmiş olmalı: en az MaxFramesInFlight frame sonra ya da waitIdle'dan sonra.
		bool readBuffer(BufferHandle buffer, std::span<std::byte> destination, uint64_t offset = 0);
		// Silme ertelenir: GPU'nun kaynağı kullanabileceği son frame bitince gerçekten silinir. Handle hemen geçersizleşir.
		void destroyBuffer(BufferHandle buffer);

		// --- Texture ---
		// mip0Data: ana seviyenin pikselleri, satırlar sıkı paketlenmiş (genişlik * getFormatSize bayt). Boş olabilir
		// (render target'lar). desc.mipLevels 0 ya da > 1 ise diğer seviyeler mip 0'dan GPU'da üretilir.
		TextureHandle createTexture(const TextureDesc& desc, std::span<const std::byte> mip0Data = {});
		// Bir bölgeyi yeniden yazar. Mip 0 güncellenirse ve texture'ın başka seviyeleri varsa onlar yeniden üretilir.
		void updateTexture(TextureHandle texture, std::span<const std::byte> data, const TextureRegion& region = {}, uint32_t mipLevel = 0);
		void destroyTexture(TextureHandle texture);
		// Geçersiz handle için nullptr. mipLevels çözülmüş haldedir.
		const TextureDesc* getTextureDesc(TextureHandle texture) const;

		// --- Sampler ---
		SamplerHandle createSampler(const SamplerDesc& desc);
		void destroySampler(SamplerHandle sampler);

		// --- Shader ---
		// Derleme başarısız olsa da geçerli bir handle döner; dosya düzeltilince hot reload ile çalışır hale gelir.
		ShaderHandle createShader(const ShaderDesc& desc);
		void destroyShader(ShaderHandle shader);
		const ShaderReflection* getShaderReflection(ShaderHandle shader) const;
		// Shader'ın oluşturulduğu tanım (aynı dosyanın başka bir giriş noktasıyla varyantı için).
		const ShaderDesc* getShaderDesc(ShaderHandle shader) const;
		// Dosyayı hemen yeniden derler ve shader'ı kullanan pipeline'ları yeniden kurar (hot reload'un elle tetiklenmesi).
		bool reloadShader(ShaderHandle shader);
		// Dosya değişiklikleri (FileWatcher): kaynağı değişen shader'lar yeniden derlenir, onları kullanan pipeline'lar
		// yeniden kurulur. Derleme başarısızsa önceki sürüm kullanılmaya devam eder. Yeniden yüklenen shader'lar döner
		// (materyaller arayüzlerini yeniden okusun diye).
		std::vector<ShaderHandle> onFilesChanged(std::span<const FileChange> changes);
		std::vector<ShaderStatus> getShaderStatuses() const;

		// --- Pipeline ---
		PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc);
		void destroyPipeline(PipelineHandle pipeline);
		ComputePipelineHandle createComputePipeline(const ComputePipelineDesc& desc);
		void destroyPipeline(ComputePipelineHandle pipeline);

		// --- Resource set ---
		ResourceSetHandle createResourceSet(const ResourceSetDesc& desc);
		void destroyResourceSet(ResourceSetHandle resourceSet);

		// --- Frame ---
		CommandList& beginFrame();
		void endFrame();
		bool isInFrame() const { return m_inFrame; }
		// Yalnızca beginFrame/endFrame arasında geçerli.
		CommandList& getCommandList();
		uint64_t getFrameNumber() const { return m_frameNumber; }
		// Frame yuvası [0, MaxFramesInFlight): frame başına çoğaltılan kaynaklar (ör. her frame yazılan Upload
		// buffer'ları) bununla seçilir; aynı yuva ancak GPU o yuvanın önceki frame'ini bitirince yeniden kullanılır.
		uint32_t getFrameIndex() const { return static_cast<uint32_t>(m_frameNumber % MaxFramesInFlight); }
		// Son tamamlanan frame'in çizim istatistikleri (draw call, üçgen sayısı).
		const CommandListStats& getLastFrameStats() const { return m_lastFrameStats; }
		// GPU'da tamamlanmış en son frame'in zaman aralıkları (CommandList::beginTimer/endTimer; MaxFramesInFlight frame geriden).
		const std::vector<GpuTiming>& getGpuTimings() const;

		void setVSync(bool enabled);
		bool isVSync() const { return m_vsync; }
		void resizeSwapchain(uint32_t width, uint32_t height);
		void waitIdle();

		// --- Cihazın yeniden oluşturulması (Application yönetir) ---
		// Bütün backend nesnelerini yıkar ve backend'i kapatır; kayıtlar ve handle'lar yaşamaya devam eder.
		void releaseBackend();
		// Verilen API ile yeni backend kurar ve bütün kaynakları desc'lerinden yeniden oluşturur.
		bool attachBackend(GraphicsAPI api, Window& window);

		// --- Backend'ler için (iç kullanım): handle -> kayıt ---
		Buffer* getBuffer(BufferHandle handle) const { return m_buffers.resolve(handle); }
		Texture* getTexture(TextureHandle handle) const { return m_textures.resolve(handle); }
		Sampler* getSampler(SamplerHandle handle) const { return m_samplers.resolve(handle); }
		GraphicsPipeline* getPipeline(PipelineHandle handle) const { return m_pipelines.resolve(handle); }
		ComputePipeline* getComputePipeline(ComputePipelineHandle handle) const { return m_computePipelines.resolve(handle); }
		ResourceSet* getResourceSet(ResourceSetHandle handle) const { return m_resourceSets.resolve(handle); }
		ShaderCompiler& getShaderCompiler() { return m_shaderCompiler; }
	private:
		bool compileShader(Shader& shader);
		void rebuildPipelinesUsing(ShaderHandle shader);
		void createPipelineNative(GraphicsPipeline& pipeline);
		void createPipelineNative(ComputePipeline& pipeline);
		// Shader'ın kaynak dosyası ya da #include ettiği dosyalardan biri bu listede mi?
		bool shaderUsesAny(const Shader& shader, const std::vector<std::wstring>& changedKeys) const;
		void recreateAllNatives();
		// Yeni backend'in ilk frame'i: kaynaklar yeniden kurulurken pencerede boş bir yükleme ekranı görünsün.
		void presentLoadingFrame();
		void deferDestroy(std::unique_ptr<NativeObject> object);
		void processDeferredDestroys(bool all);

		GraphicsAPI m_api = GraphicsAPI::None;
		std::unique_ptr<Backend> m_backend;
		ShaderCompiler m_shaderCompiler;

		ResourcePool<Buffer> m_buffers;
		ResourcePool<Texture> m_textures;
		ResourcePool<Sampler> m_samplers;
		ResourcePool<Shader> m_shaders;
		ResourcePool<GraphicsPipeline> m_pipelines;
		ResourcePool<ComputePipeline> m_computePipelines;
		ResourcePool<ResourceSet> m_resourceSets;

		struct PendingDestroy {
			uint64_t frameNumber;
			std::unique_ptr<NativeObject> object;
		};
		std::vector<PendingDestroy> m_pendingDestroys;

		uint64_t m_frameNumber = 0;
		uint32_t m_backendGeneration = 0;
		bool m_inFrame = false;
		CommandList* m_commandList = nullptr;
		CommandListStats m_lastFrameStats;
		bool m_vsync = true;
		uint32_t m_swapchainWidth = 0, m_swapchainHeight = 0;
	};
}
