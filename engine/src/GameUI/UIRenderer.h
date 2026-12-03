#pragma once
#include "Core/Base.h"
#include "GameUI/TextLayout.h"
#include "GameUI/UISystem.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	namespace RHI {
		class CommandList;
		class Device;
	}
	class AssetManager;
	class Scene;

	// Oyun arayüzünün çizimi: canvas'lardaki UIImage ve UIText'ler, toplu (batch) üçgen listeleri olarak. Aynı texture'ı
	// (ya da yazı tipini) kullanan ardışık öğeler tek çizim çağrısıdır; çizim sırası hiyerarşi sırasıdır.
	//
	//   Ekran canvas'ları: renderScreen, sahnenin son görüntüsünün (composite'ten sonra, UNorm/sRGB hedef) üstüne.
	//   Dünya canvas'ları: SceneRenderer'ın render pass'inde, sahneyle aynı derinlikle (HDR hedef, linear).
	class CATALYST_API UIRenderer {
	public:
		UIRenderer(RHI::Device& device, AssetManager& assets);
		~UIRenderer();
		UIRenderer(const UIRenderer&) = delete;
		UIRenderer& operator=(const UIRenderer&) = delete;

		// Ekran canvas'larını target'ın üstüne çizer (içeriği korunur). screenSize: yerleşimin ekran boyutu (oyun
		// görüntüsü); screenToTarget: ekran pikseli -> hedef pikseli (editörün arayüz görünümünde kaydırma ve
		// yakınlaştırma; oyunda birim matris). Çizecek bir şey varsa true.
		bool renderScreen(RHI::CommandList& commandList, Scene& scene, RHI::TextureHandle target, glm::vec2 screenSize,
			const glm::mat3& screenToTarget = glm::mat3(1.0f));

		// Dünya canvas'ları: önce (render pass dışında) prepareWorld, sonra pass'in içinde drawWorld. Hedef
		// SceneRenderer::ColorFormat + DepthFormat. Çizecek bir şey yoksa false (drawWorld çağrılmaz).
		bool prepareWorld(Scene& scene, glm::vec2 screenSize);
		void drawWorld(RHI::CommandList& commandList, const glm::mat4& viewProjection);

		// Son çizilen görünümün sayıları (testler, debug).
		uint32_t getLastDrawCalls() const { return m_lastDrawCalls; }
		uint32_t getLastQuads() const { return m_lastQuads; }
	private:
		struct Vertex {
			glm::vec2 position;		// canvas'ın UI uzayı
			glm::vec2 uv;
			uint32_t color;			// RGBA8, sRGB
			uint32_t outlineColor;
			glm::vec4 shape;		// resim: merkeze göre konum + yarı boyut
			glm::vec2 extra;		// x: köşe yarıçapı / dış çizgi kalınlığı, y: tür (0 resim, 1 yazı)
		};
		struct Batch {
			RHI::TextureHandle texture;
			uint32_t flags = 0;
			float distanceRange = 0.0f;
			uint32_t firstIndex = 0;
			uint32_t indexCount = 0;
		};
		struct CanvasDraw {
			glm::mat4 canvasToTarget{ 1.0f };	// ekran: canvas -> NDC; dünya: canvas -> dünya (çizerken viewProjection ile)
			uint32_t firstBatch = 0;
			uint32_t batchCount = 0;
		};
		// Bir çizimin geometrisi ve çağrıları (ekran ya da dünya).
		struct DrawList {
			std::vector<Vertex> vertices;
			std::vector<uint32_t> indices;
			std::vector<Batch> batches;
			std::vector<CanvasDraw> canvases;
			void clear() { vertices.clear(); indices.clear(); batches.clear(); canvases.clear(); }
		};
		// Frame yuvası başına büyüyen buffer'lar: aynı frame'de birden fazla görünüm (Scene, Game) ardışık bölgelere yazar.
		struct Chunk {
			RHI::BufferHandle vertices, indices;
			uint64_t vertexCapacity = 0, indexCapacity = 0;
			uint64_t vertexUsed = 0, indexUsed = 0;
		};
		struct FrameArena {
			std::vector<Chunk> chunks;
			uint64_t frame = UINT64_MAX;
		};
		struct Allocation {
			RHI::BufferHandle vertices, indices;
			uint32_t baseVertex = 0;
			uint32_t firstIndex = 0;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		// Bir canvas'ın öğelerini draw list'e ekler.
		void buildCanvas(const UILayout& layout, const UICanvasLayout& canvas, bool linearOutput, DrawList& list);
		void addImage(const UIElementLayout& element, Entity entity, DrawList& list, bool linearOutput);
		void addText(const UIElementLayout& element, Entity entity, DrawList& list, bool linearOutput);
		void addQuad(DrawList& list, const glm::mat3& toCanvas, glm::vec2 min, glm::vec2 max, glm::vec2 uvMin, glm::vec2 uvMax, uint32_t color,
			uint32_t outlineColor, glm::vec2 center, glm::vec2 halfSize, float extra, float kind);
		void useTexture(DrawList& list, RHI::TextureHandle texture, uint32_t flags, float distanceRange);
		bool upload(const DrawList& list, Allocation& allocation);
		void draw(RHI::CommandList& commandList, const DrawList& list, const Allocation& allocation, RHI::PipelineHandle pipeline,
			const glm::mat4& viewProjection);
		RHI::PipelineHandle getPipeline(RHI::Format colorFormat, RHI::Format depthFormat);
		RHI::ResourceSetHandle getResourceSet(RHI::TextureHandle texture);
		void purgeUnusedSets();

		RHI::Device& m_device;
		AssetManager& m_assets;
		RHI::ShaderHandle m_shader;
		RHI::SamplerHandle m_sampler;
		std::unordered_map<uint32_t, RHI::PipelineHandle> m_pipelines;	// (renk formatı, derinlik formatı)
		std::unordered_map<uint64_t, CachedSet> m_sets;
		FrameArena m_arenas[RHI::MaxFramesInFlight];

		UILayout m_layout;
		TextLayoutResult m_text;
		DrawList m_screenList;
		DrawList m_worldList;
		Allocation m_worldAllocation;
		uint32_t m_lastDrawCalls = 0;
		uint32_t m_lastQuads = 0;
	};
}
