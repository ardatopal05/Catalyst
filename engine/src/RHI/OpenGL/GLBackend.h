#pragma once
#include "RHI/RHIBackend.h"
#include "RHI/OpenGL/GLCommandList.h"

#include <array>
#include <memory>
#include <span>
#include <vector>

struct GLFWwindow;

namespace Catalyst::RHI {

	// OpenGL 4.6 + DSA backend'i. "Swapchain" GL'in varsayılan framebuffer'ıdır.
	class GLBackend final : public Backend {
	public:
		GLBackend(Device& device, Window& window);
		~GLBackend() override;

		bool isValid() const { return m_valid; }

		GraphicsAPI getAPI() const override { return GraphicsAPI::OpenGL; }
		const DeviceInfo& getInfo() const override { return m_info; }
		ShaderTarget getShaderTarget() const override { return ShaderTarget::GLSL; }
		Format getSwapchainFormat() const override { return Format::R8G8B8A8_UNorm; }
		Format getSwapchainDepthFormat() const override { return Format::D24_UNorm_S8_UInt; }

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

		uint32_t getSwapchainWidth() const { return m_width; }
		uint32_t getSwapchainHeight() const { return m_height; }
		GLint getStorageBufferAlignment() const { return m_storageAlignment; }
		const GLint* getMaxWorkGroupCount() const { return m_maxWorkGroupCount; }
		// Bağlanmamış StructuredBuffer'ların yerine (sıfırlarla dolu).
		GLuint getFallbackStorageBuffer() const { return m_fallbackStorageBuffer; }

		// Frame'in upload ring'inden uniform verisi için yer ayırır (push constant'lar).
		// Ring dolarsa cpu = nullptr döner; çağıran glNamedBufferSubData ile `buffer`'a yazar.
		struct UniformAllocation {
			GLuint buffer = 0;
			GLintptr offset = 0;
			void* cpu = nullptr;
		};
		UniformAllocation allocateUniform(uint32_t size);

		// Render target'lar için FBO (Vulkan'da framebuffer nesnesi yok; GL'de attachment kümesi başına bir FBO önbelleklenir).
		// Başarısızsa 0 döner (hata log'lanır).
		struct Attachment {
			GLuint texture = 0;
			GLenum target = GL_TEXTURE_2D;
			uint32_t mipLevel = 0;
			uint32_t layer = 0;
			bool operator==(const Attachment& other) const { return texture == other.texture && mipLevel == other.mipLevel && layer == other.layer; }
		};
		GLuint getFramebuffer(std::span<const Attachment> colors, const Attachment& depth, bool depthHasStencil);

		// GLTexture / GLSampler yıkıcıları çağırır.
		void onTextureDestroyed(GLuint id);
		void onSamplerDestroyed(GLuint id);
	private:
		struct FramebufferEntry {
			std::array<Attachment, MaxColorAttachments> colors{};
			uint32_t colorCount = 0;
			Attachment depth;
			GLuint fbo = 0;
		};
		// Frame yuvası başına GPU zaman sorguları: yuvanın fence'i beklenince sonuçlar okunur.
		struct FrameTimers {
			std::array<GLuint, MaxGpuTimersPerFrame * 2> queries{};
			std::vector<GpuTimerZone> zones;
			uint32_t count = 0;
			bool pending = false;
		};
		void resolveTimers(FrameTimers& timers);

		std::vector<FramebufferEntry> m_framebuffers;
		float m_maxAnisotropy = 1.0f;

		Device& m_device;
		GLFWwindow* m_window = nullptr;
		bool m_valid = false;
		DeviceInfo m_info;
		std::unique_ptr<GLCommandList> m_commandList;
		uint32_t m_width = 0, m_height = 0;
		GLint m_storageAlignment = 16;
		GLint m_maxWorkGroupCount[3] = { 65535, 65535, 65535 };
		GLuint m_fallbackStorageBuffer = 0;

		// Frame başına lineer upload ring'i (roadmap 2.2). Kalıcı eşlenmiş; her frame yuvası kendi bölgesini kullanır,
		// bölge yeniden kullanılmadan önce o frame'in GPU işinin bitmesi (fence) beklenir.
		static constexpr uint32_t UploadRingBytesPerFrame = 4 * 1024 * 1024;
		GLuint m_uploadRing = 0;
		std::byte* m_uploadRingMapped = nullptr;
		GLint m_uniformAlignment = 256;
		uint32_t m_frameSlot = 0;
		uint32_t m_uploadOffset = 0;
		std::array<GLsync, MaxFramesInFlight> m_frameFences{};
		GLuint m_overflowUniformBuffer = 0;
		bool m_overflowReported = false;

		std::array<FrameTimers, MaxFramesInFlight> m_timers;
		std::vector<GpuTiming> m_gpuTimings;
	};
}
