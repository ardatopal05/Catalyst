#pragma once
#include "RHI/CommandList.h"
#include "RHI/Vulkan/VKCommon.h"

#include <array>
#include <cstddef>

namespace Catalyst::RHI {
	class Device;
	class VKBackend;
	struct VKPipeline;
	struct VKTexture;

	// Vulkan komut kaydı. Bağlamalar (vertex/index buffer, resource set, push constant) CPU'da tutulur ve çizimde
	// yalnızca değişenler kaydedilir. Bir komut tamponu frame'e özel olduğu için frame başında hepsi "kirli" sayılır:
	// GL'deki gibi önceki frame'de yapılan bağlamalar sonraki frame'de de geçerli kalır.
	class VKCommandList final : public CommandList {
	public:
		VKCommandList(Device& device, VKBackend& backend);

		void beginFrame(VkCommandBuffer commandBuffer);
		// Swapchain görüntüsünü sunulabilir düzene geçirir (bu frame'de hiç çizilmediyse önce temizler).
		void endFrame();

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
	private:
		static constexpr uint32_t MaxVertexBuffers = 8;

		bool prepareDraw(bool indexed);
		bool checkOutsideRendering(const char* command) const;
		void countPrimitives(uint32_t count, uint32_t instanceCount);

		Device& m_device;
		VKBackend& m_backend;
		VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;

		const VKPipeline* m_pipeline = nullptr;	// null: çizimler atlanır (shader derlenemedi)
		VkPipeline m_boundPipeline = VK_NULL_HANDLE;
		VkPipelineLayout m_boundLayout = VK_NULL_HANDLE;
		uint32_t m_pipelinePushConstantSize = 0;

		struct VertexBinding {
			BufferHandle buffer;
			uint64_t offset = 0;
		};
		std::array<VertexBinding, MaxVertexBuffers> m_vertexBuffers{};
		uint32_t m_dirtyVertexBuffers = 0;
		BufferHandle m_indexBuffer;
		IndexType m_indexType = IndexType::U32;
		uint64_t m_indexOffset = 0;
		bool m_indexBufferDirty = true;

		std::array<ResourceSetHandle, MaxResourceSets> m_boundSets{};
		uint32_t m_dirtySets = 0;

		std::array<std::byte, MaxPushConstantSize> m_pushConstants{};
		uint32_t m_pushConstantExtent = 0;
		bool m_pushConstantsDirty = false;

		// Geçerli render pass
		bool m_inRendering = false;
		bool m_skipPass = false;
		bool m_toSwapchain = false;
		uint32_t m_targetWidth = 0, m_targetHeight = 0;
		std::array<const VKTexture*, MaxColorAttachments> m_colorTargets{};
		uint32_t m_colorTargetCount = 0;
		const VKTexture* m_depthTarget = nullptr;
		bool m_swapchainRendered = false;	// bu frame swapchain'e en az bir pass çizildi mi
	};
}
