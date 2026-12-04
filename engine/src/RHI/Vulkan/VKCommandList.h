#pragma once
#include "RHI/CommandList.h"
#include "RHI/Vulkan/VKCommon.h"

#include <array>
#include <cstddef>

namespace Catalyst::RHI {
	class Device;
	class VKBackend;
	struct VKBuffer;
	struct VKComputePipeline;
	struct VKPipeline;
	struct VKPipelineLayout;
	struct VKTexture;

	// Vulkan komut kaydı. Bağlamalar (vertex/index buffer, resource set, push constant) CPU'da tutulur ve çizimde
	// yalnızca değişenler kaydedilir. Bir komut tamponu frame'e özel olduğu için frame başında hepsi "kirli" sayılır:
	// GL'deki gibi önceki frame'de yapılan bağlamalar sonraki frame'de de geçerli kalır. Grafik ve compute bağlama
	// noktaları ayrıdır: resource set'ler ikisine de bağlanır, her biri kendi pipeline'ının layout'una göre.
	class VKCommandList final : public CommandList {
	public:
		VKCommandList(Device& device, VKBackend& backend);

		// timestampPool: frame yuvasının zaman damgası havuzu (null: zaman ölçümü yok).
		void beginFrame(VkCommandBuffer commandBuffer, VkQueryPool timestampPool);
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
		void drawIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) override;
		void drawIndexedIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) override;
		void setComputePipeline(ComputePipelineHandle pipeline) override;
		void dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) override;
		void dispatchIndirect(BufferHandle arguments, uint64_t offset) override;
		void barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) override;
		void fillBuffer(BufferHandle buffer, uint64_t offset, uint64_t size, uint32_t value) override;
		void copyBuffer(BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset, uint64_t size) override;
		void copyTextureToBuffer(TextureHandle source, uint32_t mipLevel, const TextureRegion& region, BufferHandle destination,
			uint64_t destinationOffset) override;
		void copyBufferToTexture(BufferHandle source, uint64_t sourceOffset, TextureHandle destination, uint32_t mipLevel,
			const TextureRegion& region) override;
		void beginLabel(const char* name) override;
		void endLabel() override;
	protected:
		void writeTimestamp(uint32_t query) override;
	private:
		static constexpr uint32_t MaxVertexBuffers = 8;

		bool prepareDraw(bool indexed);
		bool prepareDispatch(const char* command);
		// Pipeline'ın kullandığı ve değişmiş set'leri bağlar. false: bir set kullanılamıyor (çağrı atlanır).
		bool bindDescriptorSets(VkPipelineBindPoint bindPoint, const VKPipelineLayout& resources, uint32_t& dirtySets);
		void flushPushConstants(VkPipelineLayout layout, uint32_t pipelineSize);
		void recordDrawIndirect(bool indexed, BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride);
		bool checkOutsideRendering(const char* command) const;
		void countPrimitives(uint32_t count, uint32_t instanceCount);

		Device& m_device;
		VKBackend& m_backend;
		VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;
		VkQueryPool m_timestampPool = VK_NULL_HANDLE;

		const VKPipeline* m_pipeline = nullptr;	// null: çizimler atlanır (shader derlenemedi)
		VkPipeline m_boundPipeline = VK_NULL_HANDLE;
		VkPipelineLayout m_boundLayout = VK_NULL_HANDLE;
		uint32_t m_pipelinePushConstantSize = 0;

		const VKComputePipeline* m_computePipeline = nullptr;	// null: dispatch'ler atlanır
		VkPipeline m_boundComputePipeline = VK_NULL_HANDLE;
		VkPipelineLayout m_boundComputeLayout = VK_NULL_HANDLE;
		uint32_t m_computePushConstantSize = 0;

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
		uint32_t m_dirtySets = 0;			// grafik bağlama noktası
		uint32_t m_dirtyComputeSets = 0;	// compute bağlama noktası

		std::array<std::byte, MaxPushConstantSize> m_pushConstants{};
		uint32_t m_pushConstantExtent = 0;
		bool m_pushConstantsDirty = false;
		bool m_computePushConstantsDirty = false;

		// Geçerli render pass
		struct AttachmentTarget {
			const VKTexture* texture = nullptr;
			uint32_t mipLevel = 0, layer = 0;
			VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;	// pass içindeki düzeni
		};
		bool m_inRendering = false;
		bool m_skipPass = false;
		bool m_toSwapchain = false;
		bool m_manualStates = false;
		bool m_depthReadOnly = false;		// salt okunur derinlik: derinlik yazımı kapalı
		int8_t m_appliedDepthWrite = -1;	// kaydedilen dinamik derinlik yazımı (-1: bu komut tamponunda henüz yok)
		uint32_t m_targetWidth = 0, m_targetHeight = 0;
		std::array<AttachmentTarget, MaxColorAttachments> m_colorTargets{};
		uint32_t m_colorTargetCount = 0;
		AttachmentTarget m_depthTarget;
		bool m_swapchainRendered = false;	// bu frame swapchain'e en az bir pass çizildi mi
	};
}
