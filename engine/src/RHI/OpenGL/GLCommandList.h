#pragma once
#include "RHI/CommandList.h"
#include "RHI/OpenGL/GLResources.h"
#include "RHI/ShaderCompiler.h"

#include <array>
#include <cstddef>

namespace Catalyst::RHI {
	class Device;
	class GLBackend;

	// GL'de komutlar hemen uygulanır. Gereksiz GL çağrılarını önlemek için durum önbelleği tutulur:
	// aynı pipeline/buffer/texture tekrar bağlanırsa GL'e gidilmez.
	class GLCommandList final : public CommandList {
	public:
		GLCommandList(Device& device, GLBackend& backend);

		// Frame başında: önbellekteki bağlamalar geçerliliğini korur ama push constant'lar yeniden gönderilir.
		void beginFrame();

		void beginRendering(const RenderingInfo& info) override;
		void endRendering() override;
		void setPipeline(PipelineHandle pipeline) override;
		void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) override;
		void setIndexBuffer(BufferHandle buffer, IndexType indexType, uint64_t offset) override;
		void bindResourceSet(uint32_t set, ResourceSetHandle resourceSet) override;
		void pushConstantData(const void* data, uint32_t size, uint32_t offset) override;
		void setViewport(const Viewport& viewport) override;
		void setScissor(const Rect& scissor) override;
		void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override;
		void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) override;
		void copyBuffer(BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset, uint64_t size) override;
		void copyTextureToBuffer(TextureHandle source, uint32_t mipLevel, const TextureRegion& region, BufferHandle destination,
			uint64_t destinationOffset) override;
		void copyBufferToTexture(BufferHandle source, uint64_t sourceOffset, TextureHandle destination, uint32_t mipLevel,
			const TextureRegion& region) override;
		void beginLabel(const char* name) override;
		void endLabel() override;

		// GL silinen nesneyi bağlı olduğu birimden kendisi çözer; önbellek de unutmalı (id yeniden kullanılabilir).
		void onTextureDestroyed(GLuint id);
		void onSamplerDestroyed(GLuint id);
	private:
		static constexpr uint32_t MaxVertexBuffers = 8;

		bool prepareDraw();
		bool checkOutsideRendering(const char* command) const;
		void applyPipelineState(const GLPipeline& pipeline);
		void applyFrontFace();
		void setDepthWrite(bool enabled);
		void bindSamplers();
		void countPrimitives(uint32_t count, uint32_t instanceCount);

		Device& m_device;
		GLBackend& m_backend;

		const GLPipeline* m_pipeline = nullptr;	// geçerli pipeline'ın native'i (null: çizimler atlanır)
		uint32_t m_pipelinePushConstantSize = 0;
		GLuint m_boundVAO = 0;
		GLuint m_boundProgram = 0;

		struct VertexBinding {
			BufferHandle buffer;
			uint64_t offset = 0;
		};
		std::array<VertexBinding, MaxVertexBuffers> m_vertexBuffers{};
		uint32_t m_dirtyVertexBuffers = 0;	// bit maskesi

		BufferHandle m_indexBuffer;
		IndexType m_indexType = IndexType::U32;
		uint64_t m_indexOffset = 0;
		bool m_indexBufferDirty = false;

		std::array<std::byte, MaxPushConstantSize> m_pushConstants{};
		uint32_t m_pushConstantExtent = 0;	// yazılan en uzak bayt
		bool m_pushConstantsDirty = false;

		// Bağlı resource set'ler (sampler'lar çizimde, pipeline'ın birleşik sampler tablosuna göre bağlanır).
		std::array<ResourceSetHandle, MaxResourceSets> m_boundSets{};
		bool m_samplersDirty = false;
		std::array<GLuint, GLSLBindings::MaxTextureUnits> m_boundTextures{};
		std::array<GLuint, GLSLBindings::MaxTextureUnits> m_boundSamplers{};

		// GL durum önbelleği (pipeline durum blokları)
		struct StateCache {
			bool known = false;
			bool cullEnabled = false;
			GLenum cullFace = GL_BACK;
			GLenum frontFace = GL_CCW;
			GLenum polygonMode = GL_FILL;
			bool depthTest = false;
			bool depthWrite = true;
			GLenum depthFunc = GL_LESS;
			bool blendEnabled = false;
			GLenum blendSrcRGB = GL_ONE, blendDstRGB = GL_ZERO, blendSrcAlpha = GL_ONE, blendDstAlpha = GL_ZERO;
			GLenum blendOpRGB = GL_FUNC_ADD, blendOpAlpha = GL_FUNC_ADD;
			bool framebufferSRGB = false;
			bool upperLeftOrigin = false;
		} m_state;

		// Hedef: swapchain (GL'in varsayılan framebuffer'ı, orijin sol alt) ya da FBO (orijin sol üst, glClipControl ile).
		GLuint m_framebuffer = 0;
		uint32_t m_targetHeight = 0;	// swapchain'de viewport/scissor'ı sol üstten sol alta çevirmek için
		bool m_flipY = true;			// true: swapchain
		bool m_inRendering = false;
		bool m_skipPass = false;		// hedef hazırlanamadı: pass'teki çizimler atlanır
		uint32_t m_colorAttachmentCount = 0;
		bool m_discardDepth = false;
		bool m_depthHasStencil = false;
	};
}
