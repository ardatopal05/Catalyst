#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace Catalyst::RHI {
	struct CommandListStats {
		uint32_t drawCalls = 0;
		uint32_t triangles = 0;
		uint32_t pipelineChanges = 0;
		uint32_t renderPasses = 0;
		uint32_t swapchainPasses = 0;	// swapchain'e yapılan pass'ler (0 ise bu frame swapchain'e henüz çizilmedi)
		uint32_t skippedDraws = 0;	// pipeline'ı ya da hedefi geçersiz olduğu için atlanan çizimler (ör. shader derlenemedi)
		uint32_t copies = 0;
		uint32_t dispatches = 0;
		uint32_t barriers = 0;		// CommandList::barrier ile istenen geçişler
	};

	// Frame içindeki GPU zaman aralıkları (backend'ler zaman damgası sorgularını bu sırayla yazar).
	struct GpuTimerZone {
		std::string name;
		uint32_t depth = 0;
		uint32_t beginQuery = 0;
		uint32_t endQuery = 0;	// endTimer çağrılmadıysa beginQuery
	};

	// GPU komutlarının kaydı. Arayüz "kaydet, sonra gönder" semantiğindedir (Vulkan/D3D12); OpenGL backend'i
	// komutları hemen uygular. Global "bağlı nesne" yoktur: her şey bu nesne üzerinden ve handle'larla yapılır.
	//
	// Bir frame: Device::beginFrame() -> beginRendering -> (setPipeline, set*, draw)* -> endRendering -> Device::endFrame()
	// Compute: (render pass dışında) setComputePipeline -> bindResourceSet -> dispatch -> barrier (sonucu okuyan iş için).
	class CATALYST_API CommandList {
	public:
		virtual ~CommandList() = default;

		// Viewport ve scissor'ı hedefin tamamına ayarlar.
		virtual void beginRendering(const RenderingInfo& info) = 0;
		virtual void endRendering() = 0;

		virtual void setPipeline(PipelineHandle pipeline) = 0;
		virtual void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset = 0) = 0;
		virtual void setIndexBuffer(BufferHandle buffer, IndexType indexType, uint64_t offset = 0) = 0;
		// HLSL'deki space'e (set) bir ResourceSet bağlar.
		virtual void bindResourceSet(uint32_t set, ResourceSetHandle resourceSet) = 0;

		// Nesne başına küçük veri (en fazla MaxPushConstantSize bayt). Değerler sonraki çizimlerde de geçerli kalır.
		virtual void pushConstantData(const void* data, uint32_t size, uint32_t offset = 0) = 0;
		template<typename T>
		void pushConstants(const T& data, uint32_t offset = 0) {
			static_assert(std::is_trivially_copyable_v<T>, "Push constant verisi trivially copyable olmalı.");
			static_assert(sizeof(T) <= MaxPushConstantSize, "Push constant verisi en fazla 128 bayt olabilir.");
			pushConstantData(&data, sizeof(T), offset);
		}

		// Koordinatlar sol üst köşeden (Vulkan/D3D12 konvansiyonu); backend gerekiyorsa çevirir.
		virtual void setViewport(const Viewport& viewport) = 0;
		virtual void setScissor(const Rect& scissor) = 0;

		virtual void draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0, uint32_t firstInstance = 0) = 0;
		virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0, int32_t vertexOffset = 0, uint32_t firstInstance = 0) = 0;
		// Argümanlar GPU'daki bir buffer'dan (BufferUsage::Indirect): DrawIndirectArguments / DrawIndexedIndirectArguments
		// dizisi, aralarında stride bayt (0 = sıkı paketli). Render pass içinde; argümanları yazan iş öncesinde bariyerle
		// IndirectArgument durumuna geçirilmeli.
		virtual void drawIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) = 0;
		virtual void drawIndexedIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) = 0;

		// --- Compute (render pass dışında) ---
		// Kaynak set'leri (bindResourceSet) ve push constant'lar çizimlerle ortaktır.
		virtual void setComputePipeline(ComputePipelineHandle pipeline) = 0;
		// Thread grubu sayısı (HLSL [numthreads] grubun boyutu).
		virtual void dispatch(uint32_t groupsX, uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
		virtual void dispatchIndirect(BufferHandle arguments, uint64_t offset) = 0;

		// --- Kaynak durumları (render pass dışında) ---
		// Kaynakların durum geçişleri (bkz. ResourceState). Vulkan'da bariyer + düzen değişimi, OpenGL'de gerekiyorsa
		// glMemoryBarrier. Birden fazla geçiş tek çağrıda verilmeli (tek bariyer komutu olur).
		virtual void barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers = {}) = 0;
		void barrier(const TextureBarrier& texture) { barrier(std::span(&texture, 1)); }
		void barrier(const BufferBarrier& buffer) { barrier({}, std::span(&buffer, 1)); }
		// Buffer'ın bir aralığını 32 bitlik bir değerle doldurur (ör. sayaçları sıfırlamak). offset ve size 4'ün katı;
		// size 0 = sonuna kadar. Kopyalar gibi kendi bariyerlerini koyar.
		virtual void fillBuffer(BufferHandle buffer, uint64_t offset, uint64_t size, uint32_t value) = 0;

		// Kopyalar (render pass dışında: beginRendering/endRendering arasında çağrılamaz). Texture verisi buffer'da
		// sıkı paketlenmiş satırlar halindedir (genişlik * getFormatSize bayt); bölge {0} = mip seviyesinin tamamı.
		// buffer -> texture kopyası diğer mip seviyelerini yeniden üretmez (Device::updateTexture üretir).
		// Readback buffer'a kopyalanan veri, o frame GPU'da bittikten sonra Device::readBuffer ile okunur.
		virtual void copyBuffer(BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset, uint64_t size) = 0;
		virtual void copyTextureToBuffer(TextureHandle source, uint32_t mipLevel, const TextureRegion& region, BufferHandle destination,
			uint64_t destinationOffset = 0) = 0;
		virtual void copyBufferToTexture(BufferHandle source, uint64_t sourceOffset, TextureHandle destination, uint32_t mipLevel = 0,
			const TextureRegion& region = {}) = 0;

		// RenderDoc / Nsight / PIX yakalamalarında görünen etiket grupları.
		virtual void beginLabel(const char* name) = 0;
		virtual void endLabel() = 0;

		// GPU zaman ölçümü: aradaki komutların GPU'da sürdüğü zaman. İç içe olabilir; frame başına en fazla
		// MaxGpuTimersPerFrame aralık. Sonuçlar birkaç frame sonra Device::getGpuTimings'te (cihaz desteklemiyorsa boş).
		void beginTimer(std::string_view name);
		void endTimer();

		const CommandListStats& getStats() const { return m_stats; }
		void resetStats() { m_stats = {}; }

		// --- Backend'ler için ---
		// Frame başında zaman aralıkları sıfırlanır; frame sonunda backend kaydedilenleri alır.
		void resetTimers(bool supported) { m_timerZones.clear(); m_timerStack.clear(); m_nextTimerQuery = 0; m_timersSupported = supported; }
		std::vector<GpuTimerZone>& getTimerZones() { return m_timerZones; }
		uint32_t getTimerQueryCount() const { return m_nextTimerQuery; }
	protected:
		// Sorgu indeksine bir zaman damgası yazar (indeks < MaxGpuTimersPerFrame * 2).
		virtual void writeTimestamp(uint32_t query) = 0;

		CommandListStats m_stats;
	private:
		std::vector<GpuTimerZone> m_timerZones;
		std::vector<uint32_t> m_timerStack;	// açık aralıkların m_timerZones'taki indeksleri
		uint32_t m_nextTimerQuery = 0;
		bool m_timersSupported = false;
	};

	// GPU'daki draw*Indirect / dispatchIndirect argümanları (Vulkan/D3D12/GL'de aynı düzen).
	struct DrawIndirectArguments {
		uint32_t vertexCount, instanceCount, firstVertex, firstInstance;
	};
	struct DrawIndexedIndirectArguments {
		uint32_t indexCount, instanceCount, firstIndex;
		int32_t vertexOffset;
		uint32_t firstInstance;
	};
	struct DispatchIndirectArguments {
		uint32_t groupsX, groupsY, groupsZ;
	};

	// Kapsam sonunda etiketi kapatır: { ScopedLabel label(cmd, "Opaque"); ... }
	class ScopedLabel {
	public:
		ScopedLabel(CommandList& commandList, const char* name) : m_commandList(commandList) { m_commandList.beginLabel(name); }
		~ScopedLabel() { m_commandList.endLabel(); }
		ScopedLabel(const ScopedLabel&) = delete;
		ScopedLabel& operator=(const ScopedLabel&) = delete;
	private:
		CommandList& m_commandList;
	};

	// Etiket + GPU zaman ölçümü: { ScopedGpuZone zone(cmd, "Shadows"); ... }
	class ScopedGpuZone {
	public:
		ScopedGpuZone(CommandList& commandList, const char* name) : m_commandList(commandList) {
			m_commandList.beginLabel(name);
			m_commandList.beginTimer(name);
		}
		~ScopedGpuZone() {
			m_commandList.endTimer();
			m_commandList.endLabel();
		}
		ScopedGpuZone(const ScopedGpuZone&) = delete;
		ScopedGpuZone& operator=(const ScopedGpuZone&) = delete;
	private:
		CommandList& m_commandList;
	};
}
