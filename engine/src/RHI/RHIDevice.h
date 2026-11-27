#pragma once
#include "Core/Base.h"
#include "Core/ResourcePool.h"
#include "RHI/CommandList.h"
#include "RHI/GraphicsAPI.h"
#include "RHI/RHITypes.h"
#include "RHI/ShaderCompiler.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <span>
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
		const DeviceInfo& getInfo() const;
		Format getSwapchainFormat() const;
		Format getSwapchainDepthFormat() const;

		// --- Buffer ---
		BufferHandle createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData = {});
		template<typename T>
		BufferHandle createBuffer(const BufferDesc& desc, std::span<const T> initialData) { return createBuffer(desc, std::as_bytes(initialData)); }
		void updateBuffer(BufferHandle buffer, std::span<const std::byte> data, uint64_t offset = 0);
		template<typename T>
		void updateBuffer(BufferHandle buffer, const T& value, uint64_t offset = 0) { updateBuffer(buffer, std::as_bytes(std::span<const T>(&value, 1)), offset); }
		// Silme ertelenir: GPU'nun kaynağı kullanabileceği son frame bitince gerçekten silinir. Handle hemen geçersizleşir.
		void destroyBuffer(BufferHandle buffer);

		// --- Shader ---
		// Derleme başarısız olsa da geçerli bir handle döner; dosya düzeltilince hot reload ile çalışır hale gelir.
		ShaderHandle createShader(const ShaderDesc& desc);
		void destroyShader(ShaderHandle shader);
		const ShaderReflection* getShaderReflection(ShaderHandle shader) const;

		// --- Pipeline ---
		PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc);
		void destroyPipeline(PipelineHandle pipeline);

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
		// Son tamamlanan frame'in çizim istatistikleri (draw call, üçgen sayısı).
		const CommandListStats& getLastFrameStats() const { return m_lastFrameStats; }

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
		GraphicsPipeline* getPipeline(PipelineHandle handle) const { return m_pipelines.resolve(handle); }
		ResourceSet* getResourceSet(ResourceSetHandle handle) const { return m_resourceSets.resolve(handle); }
		ShaderCompiler& getShaderCompiler() { return m_shaderCompiler; }
	private:
		bool compileShader(Shader& shader);
		void createPipelineNative(GraphicsPipeline& pipeline);
		void recreateAllNatives();
		void checkShaderHotReload();
		void deferDestroy(std::unique_ptr<NativeObject> object);
		void processDeferredDestroys(bool all);

		GraphicsAPI m_api = GraphicsAPI::None;
		std::unique_ptr<Backend> m_backend;
		ShaderCompiler m_shaderCompiler;

		ResourcePool<Buffer> m_buffers;
		ResourcePool<Shader> m_shaders;
		ResourcePool<GraphicsPipeline> m_pipelines;
		ResourcePool<ResourceSet> m_resourceSets;

		struct PendingDestroy {
			uint64_t frameNumber;
			std::unique_ptr<NativeObject> object;
		};
		std::vector<PendingDestroy> m_pendingDestroys;

		uint64_t m_frameNumber = 0;
		bool m_inFrame = false;
		CommandList* m_commandList = nullptr;
		CommandListStats m_lastFrameStats;
		bool m_vsync = true;
		uint32_t m_swapchainWidth = 0, m_swapchainHeight = 0;
		std::chrono::steady_clock::time_point m_lastHotReloadCheck{};
	};
}
