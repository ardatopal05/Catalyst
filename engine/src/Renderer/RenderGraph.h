#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace Catalyst {
	namespace RHI {
		class CommandList;
		class Device;
	}

	// Render graph (roadmap 10.1): bir görünümün frame'i, geçişler (pass) ve okuyup yazdıkları texture/buffer'lar bildirilerek
	// kurulur; graph bunu derler ve çalıştırır:
	//   - çıktıya (içe aktarılan texture'lara) katkısı olmayan pass'leri atar,
	//   - kaynak durum geçişlerini (bariyerleri) ve attachment'ların store op'larını kendisi koyar,
	//   - geçici texture'ları havuzdan verir; ömürleri çakışmayan aynı tanımlı texture'lar tek fiziksel texture'ı paylaşır,
	//     geçici buffer'lar da havuzdan gelir (paylaşılmaz),
	//   - her pass'i GPU zaman aralığına sarar (Device::getGpuTimings: graph'ın adı, altında pass'ler).
	//
	//   RenderGraph& graph = ...; graph.reset("Sahne");
	//   const RGTexture output = graph.importTexture("Output", handle, desc);
	//   const RGTexture color = graph.createTexture({ .name = "SceneColor", .width = w, .height = h, .format = ... });
	//   graph.addPass("Opaque").color(color, RHI::LoadOp::Clear, clear).execute([&](RGContext& context) { ... });
	//   graph.addPass("Composite").sample(color).color(output, RHI::LoadOp::DontCare).execute(...);
	//   graph.compile();
	//   graph.execute(commandList, pool);
	//
	// Kurallar: pass'ler eklendiği sırayla çalışır; bir pass yalnızca bildirdiği texture'lara dokunur. Geçici bir texture'ın
	// ilk kullanımı yazma olmalı (içeriği frame'den frame'e korunmaz). İçe aktarılan texture'lar graph'tan önce ve sonra
	// dinlenme durumundadır (RHI::getRestingState). Pass graph'ı bilmeyen RHI kodu çağırıyorsa (kopyalar, kendi
	// beginRendering'i) texture'ı RGAccess::External ile bildirir: o pass'te dinlenme durumunda olur.
	// Durumlar şimdilik texture'ın tamamı için tutulur (mip/katman başına değil). Buffer'ların dinlenme durumu ShaderRead'dir;
	// fillBuffer/copyBuffer kendi bariyerlerini koyar, onları çağıran pass buffer'ı External(Write) ile bildirir.

	// Graph'taki bir texture (yalnızca kurulduğu frame'de geçerli).
	struct RGTexture {
		uint32_t index = UINT32_MAX;
		bool isValid() const { return index != UINT32_MAX; }
		bool operator==(const RGTexture&) const = default;
	};

	// Graph'taki bir buffer (yalnızca kurulduğu frame'de geçerli).
	struct RGBuffer {
		uint32_t index = UINT32_MAX;
		bool isValid() const { return index != UINT32_MAX; }
		bool operator==(const RGBuffer&) const = default;
	};

	// Geçici buffer (GPU belleğinde). usage: pass bildirimlerinden çıkarılanlara (Storage, Indirect) eklenecek bayraklar
	// (ör. graph dışı kopya için CopySrc). Her frame içeriği tanımsız başlar. name sabit bir metin olmalı.
	struct RGBufferDesc {
		const char* name = "Buffer";
		uint64_t size = 0;
		RHI::BufferUsage usage = RHI::BufferUsage::None;
	};

	// Geçici texture. Kullanım bayrakları pass'lerin bildirimlerinden çıkarılır. name sabit bir metin olmalı (saklanır).
	struct RGTextureDesc {
		const char* name = "Texture";
		uint32_t width = 1, height = 1;
		RHI::Format format = RHI::Format::R8G8B8A8_UNorm;
		uint32_t mipLevels = 1;
		RHI::TextureDimension dimension = RHI::TextureDimension::Texture2D;
		uint32_t arrayLayers = 1;
		uint32_t depth = 1;
	};

	enum class RGAccess : uint8_t {
		Sampled,		// shader'da örneklenir; buffer: StructuredBuffer olarak okunur (ShaderRead)
		StorageRead,	// RWTexture / RWStructuredBuffer olarak okunur
		StorageWrite,	// RWTexture / RWStructuredBuffer olarak yazılır (okunabilir de)
		ColorTarget,	// render target
		DepthTarget,	// derinlik testi ve yazma
		DepthRead,		// salt okunur derinlik (test; aynı pass'te Sampled da olabilir)
		External,		// graph dışı RHI kodu okur (dinlenme durumunda)
		ExternalWrite,	// graph dışı RHI kodu yazar (dinlenme durumunda; önceki içerik korunur sayılır)
		Indirect,		// buffer: dispatchIndirect / draw*Indirect argümanları
	};

	enum class RGPassType : uint8_t {
		Graphics,	// hedeflere çizer: graph beginRendering/endRendering çağırır
		Compute,	// dispatch'ler
		Other,		// kopyalar, graph dışı RHI kodu
	};

	class RenderGraph;

	// Pass'in çalışırken gördüğü: komut listesi ve kaynakların fiziksel karşılıkları.
	class CATALYST_API RGContext {
	public:
		RGContext(RHI::CommandList& commandList, const RenderGraph& graph) : commandList(commandList), m_graph(graph) {}
		RHI::CommandList& commandList;
		RHI::TextureHandle getTexture(RGTexture texture) const;
		uint32_t getWidth(RGTexture texture) const;
		uint32_t getHeight(RGTexture texture) const;
		RHI::BufferHandle getBuffer(RGBuffer buffer) const;
	private:
		const RenderGraph& m_graph;
	};

	using RGExecuteFunction = std::function<void(RGContext&)>;

	// Derleme sonrası graph'ın tarifi: editörün Render Graph paneli ve testler için. Adlar sabit metinlerdir.
	struct RenderGraphReport {
		struct Pass {
			const char* name = "";
			RGPassType type = RGPassType::Graphics;
			bool culled = false;
			bool sideEffect = false;
			uint32_t firstUse = 0, useCount = 0;	// uses dizisinde
			uint32_t barrierCount = 0;			// pass'ten önce konan geçişler
		};
		struct Use {
			uint32_t resource = 0;	// buffer ? buffers : textures dizisinde
			bool buffer = false;
			RGAccess access = RGAccess::Sampled;
		};
		struct Texture {
			const char* name = "";
			uint32_t width = 0, height = 0;
			RHI::Format format = RHI::Format::Unknown;
			RHI::TextureDimension dimension = RHI::TextureDimension::Texture2D;
			uint32_t depth = 1;					// 3D texture'ın dilimleri
			RHI::TextureUsage usage = RHI::TextureUsage::None;
			bool imported = false;
			bool swapchain = false;
			bool used = false;					// atılmayan bir pass kullanıyor
			uint32_t firstPass = 0, lastPass = 0;	// ömrü (pass sırası)
			uint32_t physical = UINT32_MAX;		// geçicilerde fiziksel texture yuvası (paylaşanlar aynı)
			uint64_t bytes = 0;
		};
		struct Buffer {
			const char* name = "";
			uint64_t size = 0;
			RHI::BufferUsage usage = RHI::BufferUsage::None;
			bool imported = false;
			bool used = false;
			uint32_t firstPass = 0, lastPass = 0;
		};
		const char* name = "";
		std::vector<Pass> passes;
		std::vector<Use> uses;
		std::vector<Texture> textures;
		std::vector<Buffer> buffers;
		uint32_t physicalTextures = 0;		// geçicilerin kullandığı fiziksel texture sayısı
		uint64_t transientBytes = 0;		// onların ve geçici buffer'ların toplam boyutu
		uint32_t barriers = 0;
		double cpuMilliseconds = 0.0;		// graph'ın kendi işi: derleme + çalıştırırken hazırlık (havuz, bariyer ve hedef listeleri)
		double rhiMilliseconds = 0.0;		// graph'ın verdiği RHI komutları: bariyerler, beginRendering/endRendering, GPU aralıkları
	};

	// Geçici texture ve buffer'ların havuzu: graph'lar (görünümler, frame'ler) arasında paylaşılır. Bir frame boyunca
	// kullanılmayanlar bırakılır (ertelenmiş silme).
	class CATALYST_API RenderGraphPool {
	public:
		explicit RenderGraphPool(RHI::Device& device) : m_device(device) {}
		~RenderGraphPool();
		RenderGraphPool(const RenderGraphPool&) = delete;
		RenderGraphPool& operator=(const RenderGraphPool&) = delete;

		// name: yeni texture oluşturulursa debug adı ("RenderGraph.<name>").
		RHI::TextureHandle acquire(const RHI::TextureDesc& desc, const char* name = nullptr);
		RHI::BufferHandle acquireBuffer(uint64_t size, RHI::BufferUsage usage, const char* name = nullptr);
		// Graph bitince: edinilenler sonraki graph'a açılır.
		void releaseAll();
		uint32_t getTextureCount() const { return static_cast<uint32_t>(m_entries.size()); }
		uint32_t getBufferCount() const { return static_cast<uint32_t>(m_buffers.size()); }
		uint64_t getBytes() const;
	private:
		struct Entry {
			RHI::TextureDesc desc;
			RHI::TextureHandle texture;
			uint64_t lastUsedFrame = 0;
			bool acquired = false;
		};
		struct BufferEntry {
			uint64_t size = 0;
			RHI::BufferUsage usage = RHI::BufferUsage::None;
			RHI::BufferHandle buffer;
			uint64_t lastUsedFrame = 0;
			bool acquired = false;
		};
		void collect();

		RHI::Device& m_device;
		std::vector<Entry> m_entries;
		std::vector<BufferEntry> m_buffers;
		uint64_t m_collectedFrame = UINT64_MAX;
	};

	class CATALYST_API RenderGraph {
	public:
		// Pass'i tarif eden zincir (addPass döner).
		class CATALYST_API PassBuilder {
		public:
			PassBuilder& sample(RGTexture texture) { return use(texture, RGAccess::Sampled); }
			PassBuilder& storageRead(RGTexture texture) { return use(texture, RGAccess::StorageRead); }
			PassBuilder& storageWrite(RGTexture texture) { return use(texture, RGAccess::StorageWrite); }
			PassBuilder& external(RGTexture texture, bool writes = false) { return use(texture, writes ? RGAccess::ExternalWrite : RGAccess::External); }
			// Buffer'lar: StructuredBuffer okuma, RWStructuredBuffer, indirect argümanlar, graph dışı kod (fillBuffer, kopyalar).
			PassBuilder& read(RGBuffer buffer) { return use(buffer, RGAccess::Sampled); }
			PassBuilder& storageRead(RGBuffer buffer) { return use(buffer, RGAccess::StorageRead); }
			PassBuilder& storageWrite(RGBuffer buffer) { return use(buffer, RGAccess::StorageWrite); }
			PassBuilder& indirect(RGBuffer buffer) { return use(buffer, RGAccess::Indirect); }
			PassBuilder& external(RGBuffer buffer, bool writes = false) { return use(buffer, writes ? RGAccess::ExternalWrite : RGAccess::External); }
			// Render target (bildirim sırası = attachment sırası).
			PassBuilder& color(RGTexture texture, RHI::LoadOp load, RHI::ClearColor clear = {}, uint32_t mipLevel = 0, uint32_t arrayLayer = 0);
			PassBuilder& depth(RGTexture texture, RHI::LoadOp load, float clearDepth = 0.0f, uint32_t mipLevel = 0, uint32_t arrayLayer = 0);
			// Salt okunur derinlik (LoadOp::Load).
			PassBuilder& depthRead(RGTexture texture, uint32_t mipLevel = 0, uint32_t arrayLayer = 0);
			// Çıktısı kullanılmasa da atılmaz (ör. CPU'ya okunacak veri).
			PassBuilder& sideEffect();
			void execute(RGExecuteFunction function);
		private:
			friend class RenderGraph;
			PassBuilder(RenderGraph& graph, uint32_t pass) : m_graph(graph), m_pass(pass) {}
			PassBuilder& use(RGTexture texture, RGAccess access);
			PassBuilder& use(RGBuffer buffer, RGAccess access);
			RenderGraph& m_graph;
			uint32_t m_pass;
		};

		RenderGraph() = default;
		RenderGraph(const RenderGraph&) = delete;
		RenderGraph& operator=(const RenderGraph&) = delete;

		// Yeni bir frame/görünüm için boşaltır (bellek yeniden kullanılır). name: sabit metin.
		void reset(const char* name);
		const char* getName() const { return m_name; }

		RGTexture createTexture(const RGTextureDesc& desc);
		// Graph dışında yaşayan texture (render target, görünümün çıktısı). desc: texture'ın tanımı (dinlenme durumu için).
		RGTexture importTexture(const char* name, RHI::TextureHandle texture, const RHI::TextureDesc& desc);
		// Swapchain'in arka tamponu: durumlarını backend yönetir; ona çizen pass'in bütün hedefleri swapchain olmalı.
		RGTexture importSwapchain(uint32_t width, uint32_t height);
		// Adıyla (debug görünümleri). Yoksa geçersiz.
		RGTexture findTexture(std::string_view name) const;
		const RGTextureDesc& getDesc(RGTexture texture) const { return m_textures[texture.index].desc; }

		RGBuffer createBuffer(const RGBufferDesc& desc);
		// Graph dışında yaşayan buffer (ör. frame'den frame'e taşınan veri). Önce ve sonra ShaderRead durumundadır.
		RGBuffer importBuffer(const char* name, RHI::BufferHandle buffer, uint64_t size);
		const RGBufferDesc& getDesc(RGBuffer buffer) const { return m_buffers[buffer.index].desc; }

		PassBuilder addPass(const char* name, RGPassType type = RGPassType::Graphics);

		// Pass'leri atar, ömürleri, fiziksel yuvaları, store op'ları ve bariyerleri hesaplar. GPU gerektirmez.
		void compile();
		// Derlenmiş graph'ı kaydeder. Fiziksel texture'lar havuzdan; bitince havuza geri verilir.
		void execute(RHI::CommandList& commandList, RenderGraphPool& pool);

		const RenderGraphReport& getReport() const { return m_report; }

		// Derleme sonucu (testler): pass'ten önceki geçişler ve graph sonunda içe aktarılanların dinlenme durumuna dönüşü.
		struct Transition {
			uint32_t resource = 0;	// buffer ? buffer : texture indisi
			bool buffer = false;
			RHI::ResourceState before = RHI::ResourceState::Undefined;
			RHI::ResourceState after = RHI::ResourceState::Undefined;
		};
		std::span<const Transition> getTransitions(uint32_t pass) const;
		std::span<const Transition> getFinalTransitions() const;
		RHI::StoreOp getStoreOp(uint32_t pass, RGTexture texture) const;
	private:
		friend class RGContext;
		struct TextureNode {
			RGTextureDesc desc;
			RHI::TextureHandle imported;		// içe aktarılmışsa
			RHI::TextureUsage importedUsage = RHI::TextureUsage::None;
			bool isImported = false;
			bool isSwapchain = false;
			// Derleme
			RHI::TextureUsage usage = RHI::TextureUsage::None;
			uint32_t firstPass = UINT32_MAX, lastPass = 0;
			uint32_t physical = UINT32_MAX;
			RHI::TextureHandle resolved;		// çalışırken
		};
		struct Attachment {
			RGTexture texture;
			RHI::LoadOp load = RHI::LoadOp::Clear;
			RHI::StoreOp store = RHI::StoreOp::Store;
			RHI::ClearColor clear;
			float clearDepth = 0.0f;
			uint32_t mipLevel = 0, arrayLayer = 0;
			bool readOnly = false;
		};
		struct PassNode {
			const char* name = "";
			RGPassType type = RGPassType::Graphics;
			bool sideEffect = false;
			bool culled = false;
			uint32_t firstUse = 0, useCount = 0;
			std::array<Attachment, RHI::MaxColorAttachments> colors{};
			uint32_t colorCount = 0;
			bool hasDepth = false;
			Attachment depth;
			RGExecuteFunction function;
			uint32_t firstTransition = 0, transitionCount = 0;
		};
		struct BufferNode {
			RGBufferDesc desc;
			RHI::BufferHandle imported;
			bool isImported = false;
			// Derleme
			RHI::BufferUsage usage = RHI::BufferUsage::None;
			uint32_t firstPass = UINT32_MAX, lastPass = 0;
			RHI::BufferHandle resolved;			// çalışırken
		};
		struct UseNode {
			uint32_t resource = 0;
			bool buffer = false;
			RGAccess access = RGAccess::Sampled;
			RHI::LoadOp load = RHI::LoadOp::Load;	// hedeflerde
		};
		struct PhysicalSlot {
			RHI::TextureDesc desc;
			uint32_t lastPass = 0;
		};

		void addUse(uint32_t pass, uint32_t resource, bool buffer, RGAccess access, RHI::LoadOp load = RHI::LoadOp::Load);
		// Derlemede texture ve buffer'lar tek dizide: önce texture'lar, sonra buffer'lar.
		uint32_t slotOf(const UseNode& use) const { return use.buffer ? static_cast<uint32_t>(m_textures.size()) + use.resource : use.resource; }
		const char* resourceName(const UseNode& use) const { return use.buffer ? m_buffers[use.resource].desc.name : m_textures[use.resource].desc.name; }
		RHI::ResourceState restingState(const TextureNode& texture) const;
		void buildReport();

		const char* m_name = "";
		std::vector<TextureNode> m_textures;
		std::vector<BufferNode> m_buffers;
		std::vector<PassNode> m_passes;
		std::vector<UseNode> m_uses;
		std::vector<Transition> m_transitions;
		std::vector<Transition> m_finalTransitions;
		std::vector<PhysicalSlot> m_physical;
		std::vector<RHI::TextureHandle> m_physicalTextures;
		// Derleme ara verisi (yeniden kullanılır)
		std::vector<uint8_t> m_needed;
		std::vector<RHI::ResourceState> m_states;
		std::vector<uint8_t> m_written;
		std::vector<RHI::TextureBarrier> m_barrierScratch;
		std::vector<RHI::BufferBarrier> m_bufferBarrierScratch;
		RHI::RenderingInfo m_renderingInfo;
		bool m_compiled = false;
		double m_compileMilliseconds = 0.0;
		RenderGraphReport m_report;
	};
}
