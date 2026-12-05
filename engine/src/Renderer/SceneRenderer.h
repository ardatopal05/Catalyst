#pragma once
#include "Core/Base.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/RenderGraph.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	namespace RHI {
		class CommandList;
		class Device;
	}
	class AssetManager;
	class Scene;
	struct AABB;
	struct GpuMesh;
	struct MeshSkin;
	struct SkinnedMeshRenderer;
	struct Submesh;
	struct RenderView;
	class UIRenderer;

	struct SceneRenderSettings {
		bool wireframe = false;
		bool debugDraw = true;			// RenderView::debugDraw açık görünümlerde
		bool frustumCulling = true;
		float exposure = 1.0f;
	};

	// Son çizilen görünümün sayıları (debug paneli).
	struct SceneRenderStats {
		uint32_t renderers = 0;		// aktif MeshRenderer'lar ve SkinnedMeshRenderer'lar
		uint32_t culled = 0;		// kameranın görüş hacminin dışında kalanlar
		uint32_t loading = 0;		// mesh'i henüz yüklenmemiş olanlar
		uint32_t drawCalls = 0;
		uint32_t lights = 0;		// directional dahil
	};

	// Sahneyi kendisi okuyan renderer (roadmap 5.5): kullanıcı çizim çağrısı yapmaz; sahnedeki her aktif
	// MeshRenderer, Light ve Camera'dan çizim kendiliğinden çıkar. Mesh ve materyaller asset'tir (roadmap 6.3):
	// MeshRenderer'daki referanslar AssetManager'dan çözülür; pipeline'lar materyalin shader'ına göre kurulur.
	//
	//   extract : sahneden render verisi (dünya matrisleri, mesh/materyal, ışıklar)
	//   prepare : frustum culling, opak / saydam ayrımı, sıralama (opaklar durum + önden arkaya, saydamlar arkadan öne)
	//   submit  : RHI komutları (Blinn-Phong, bir directional + MaxLocalLights nokta/spot ışık)
	//
	// Her görünüm bir render graph'tır (Renderer/RenderGraph.h): "Opaque" -> "Transparent" -> "Overlays" (debug çizgileri,
	// dünyadaki arayüz) -> "Composite" (HDR -> görünümün çıktısı). Ara texture'lar (SceneColor, SceneDepth) graph'ın
	// havuzundan gelir; görünümler ve frame'ler arasında paylaşılır. Derinlik reverse-Z'dir (temizleme 0, karşılaştırma
	// Greater). RenderView::debugTexture ile çıktıya bir ara texture gösterilir (SceneColor, SceneDepth, SceneNormals).
	//
	// Kullanım (frame başına en fazla MaxViewsPerFrame görünüm):
	//   renderer.render(cmd, scene, RenderView::fromEntity(displayTarget, camera));   // displayTarget: UNorm
	// Global/statik durum yok: aynı frame'de aynı ya da farklı sahnelerden birden fazla görünüm çizilebilir.
	class CATALYST_API SceneRenderer {
	public:
		static constexpr RHI::Format ColorFormat = RHI::Format::R16G16B16A16_Float;	// linear HDR
		static constexpr RHI::Format DepthFormat = RHI::Format::D32_Float;	// reverse-Z: yakın 1, uzak 0
		static constexpr RHI::Format NormalsFormat = RHI::Format::R10G10B10A2_UNorm;	// debug görünümü (SceneNormals)
		static constexpr uint32_t MaxViewsPerFrame = 4;
		static constexpr uint32_t MaxLocalLights = 16;	// nokta + spot (en yakınlar); Faz 10'da clustered forward
		static constexpr uint32_t MaxJoints = 256;		// skin'li mesh başına eklem (Lit.hlsl'deki MaxJoints)

		SceneRenderer(RHI::Device& device, AssetManager& assets);
		~SceneRenderer();
		SceneRenderer(const SceneRenderer&) = delete;
		SceneRenderer& operator=(const SceneRenderer&) = delete;

		SceneRenderSettings& getSettings() { return m_settings; }
		const SceneRenderStats& getLastStats() const { return m_stats; }

		// Sahneyi view.output'a (geçersizse swapchain'e) çizer (önce sahnenin dünya matrislerini günceller).
		void render(RHI::CommandList& commandList, Scene& scene, const RenderView& view);

		// HDR kaynağı UNorm bir hedefe kopyalar: pozlama + linear -> sRGB. output geçersizse swapchain'e. (render() bunu
		// kendi graph'ında yapar; graph dışındaki HDR texture'lar için.)
		void composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output = {});

		// Editör (fareyle seçme, roadmap 7.4): görünümdeki nesneler kendi entity kimliklerini (entt handle + 1; 0 boş)
		// view.output'a (R32_UInt, Sampled | ColorAttachment) yazar; derinlik graph'ın geçici texture'ı. Bir görünüm yuvası
		// kullanır (MaxViewsPerFrame). Sonuç SceneHost::makeEntity(scene, id - 1) ile entity'ye çevrilir.
		static constexpr RHI::Format EntityIdFormat = RHI::Format::R32_UInt;
		void renderEntityIds(RHI::CommandList& commandList, Scene& scene, const RenderView& view);

		// Oyun arayüzü: ekran canvas'larını output'un (composite'in çıktısı) üstüne çizer. screenSize: arayüzün yerleşim
		// boyutu (oyun görüntüsü); screenToTarget: ekran pikseli -> hedef pikseli (editörün arayüz görünümünde kaydırma ve
		// yakınlaştırma). Dünya canvas'ları render() içinde, sahneyle birlikte çizilir.
		void renderUI(RHI::CommandList& commandList, Scene& scene, RHI::TextureHandle output, glm::vec2 screenSize,
			const glm::mat3& screenToTarget = glm::mat3(1.0f));
		UIRenderer& getUIRenderer() { return *m_ui; }

		// Görünümlerin son derlenen graph'ları (editörün Render Grafiği paneli). Görünüm adına göre; birkaç saniye
		// çizilmeyen görünümünki silinir.
		struct ViewGraph {
			std::string name;
			uint64_t frame = 0;
			RenderGraphReport report;
		};
		std::span<const ViewGraph> getViewGraphs() const { return m_viewGraphs; }
		const RenderGraphPool& getGraphPool() const { return m_pool; }
	private:
		// Lit.hlsl'deki `struct LocalLight` ile aynı düzen.
		struct LocalLightData {
			glm::vec4 position;		// xyz, w: menzil
			glm::vec4 color;		// rgb: linear renk * yoğunluk, w: 0 nokta, 1 spot
			glm::vec4 direction;	// xyz: spot'un yönü, w: cos(dış yarım açı)
			glm::vec4 parameters;	// x: cos(iç yarım açı)
		};
		// Lit.hlsl'deki `cbuffer Frame` ile aynı düzen.
		struct FrameUniforms {
			glm::mat4 viewProjection;
			glm::vec4 cameraPosition;
			glm::vec4 lightDirection;
			glm::vec4 lightColor;
			glm::vec4 ambientColor;
			glm::uvec4 lightCount;	// x: yerel ışık sayısı
			LocalLightData lights[MaxLocalLights];
		};
		struct ObjectData {
			glm::mat4 model;
			glm::mat4 normalMatrix;
		};
		struct DrawItem {
			uint64_t sortKey;
			const GpuMesh* mesh;
			const Submesh* submesh;
			const GpuMaterial* material;
			RHI::PipelineHandle pipeline;
			const glm::mat4* world;
			const glm::mat4* normalMatrix;
			uint32_t entity;
			RHI::ResourceSetHandle skin;	// skin'li çizimde eklem matrisleri (set 2); geçersizse normal mesh
		};
		// Bir SkinnedMeshRenderer'ın eklem matrisleri: frame yuvası başına bir uniform buffer (kullanılmayınca bırakılır).
		struct SkinBuffers {
			RHI::BufferHandle buffers[RHI::MaxFramesInFlight];
			RHI::ResourceSetHandle sets[RHI::MaxFramesInFlight];
			uint64_t uploadedFrame = UINT64_MAX;
			uint64_t lastUsedFrame = 0;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		void createPipelines();
		// Materyalin shader'ı + çift taraflılık + wireframe (+ skin) için pipeline (ilk istendiğinde kurulur).
		RHI::PipelineHandle getMaterialPipeline(RHI::ShaderHandle shader, bool doubleSided, bool wireframe, bool skinned = false);
		// Shader'ın skin'li varyantı (aynı dosya, VSSkinned giriş noktası). Dosyada yoksa varsayılan Lit'inki.
		RHI::ShaderHandle getSkinnedShader(RHI::ShaderHandle shader);
		// Skin'li mesh'in eklem matrislerini hesaplar (sınırlar için) ve frame'de bir kez yükler; eklem matrislerinin set'i.
		RHI::ResourceSetHandle prepareSkin(Scene& scene, uint32_t entity, const SkinnedMeshRenderer& renderer, const MeshSkin& skin,
			const glm::mat4& world, AABB& bounds, const AABB& meshBounds);
		void releaseUnusedSkins();
		RHI::PipelineHandle getCompositePipeline(RHI::Format format);
		void extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms);
		void extractDrawItems(Scene& scene, const RenderView& view);
		void drawDebugLines(RHI::CommandList& commandList);
		enum class DrawMode : uint8_t { Lit, EntityId, Normals };
		void submitDrawItems(RHI::CommandList& commandList, size_t begin, size_t end, DrawMode mode);
		// Debug görünümü: texture'ın biçimine göre DebugView.hlsl'in bir giriş noktası.
		enum class DebugViewMode : uint8_t { Color, UNorm, Depth };
		RHI::PipelineHandle getDebugViewPipeline(DebugViewMode mode, RHI::Format format);
		// Tek texture'lı resource set'ler (önbellekli; kind: 0 composite, 1 + DebugViewMode).
		RHI::ResourceSetHandle getTextureSet(RHI::TextureHandle texture, uint32_t kind);
		bool beginView(const char* what);
		void storeGraphReport(const char* name);

		RHI::Device& m_device;
		AssetManager& m_assets;
		std::unique_ptr<UIRenderer> m_ui;
		SceneRenderSettings m_settings;
		SceneRenderStats m_stats;

		RHI::ShaderHandle m_debugShader, m_compositeShader, m_normalsShader, m_normalsSkinnedShader;
		RHI::ShaderHandle m_debugViewShaders[3];	// DebugViewMode
		std::unordered_map<uint64_t, RHI::PipelineHandle> m_materialPipelines;
		RHI::PipelineHandle m_debugPipeline;
		RHI::ShaderHandle m_entityIdShader, m_entityIdSkinnedShader;
		RHI::PipelineHandle m_entityIdPipelines[2];	// [0] arka yüzler kırpılır, [1] iki taraflı
		RHI::PipelineHandle m_entityIdSkinnedPipelines[2];
		RHI::PipelineHandle m_normalsPipelines[2], m_normalsSkinnedPipelines[2];
		std::unordered_map<uint32_t, RHI::PipelineHandle> m_debugViewPipelines;	// (format << 2) | mode
		std::unordered_map<uint64_t, RHI::ShaderHandle> m_skinnedShaders;	// materyal shader'ı -> skin'li varyantı
		std::unordered_map<uint64_t, SkinBuffers> m_skins;					// (sahne, entity) -> eklem matrisleri
		std::vector<glm::mat4> m_skinMatrices;
		std::vector<glm::vec4> m_skinRows;
		std::unordered_map<RHI::Format, RHI::PipelineHandle> m_compositePipelines;
		RHI::SamplerHandle m_compositeSampler;

		// Frame verisi: frame yuvası x görünüm başına ayrı buffer (GPU önceki frame'i okurken üzerine yazılmasın).
		RHI::BufferHandle m_frameBuffers[RHI::MaxFramesInFlight][MaxViewsPerFrame];
		RHI::ResourceSetHandle m_frameSets[RHI::MaxFramesInFlight][MaxViewsPerFrame];

		RHI::BufferHandle m_debugVertexBuffers[RHI::MaxFramesInFlight];
		uint64_t m_debugVertexCapacity[RHI::MaxFramesInFlight]{};
		uint64_t m_debugUploadedFrame = 0;
		uint32_t m_debugVertexCount = 0;

		std::unordered_map<uint64_t, CachedSet> m_textureSets;

		RenderGraphPool m_pool;
		RenderGraph m_graph;
		std::vector<ViewGraph> m_viewGraphs;
		// Çizilen görünümün pass'lerinin okuduğu (lambda'lar küçük kalsın diye üye).
		glm::mat4 m_gpuViewProjection{ 1.0f };
		struct DebugViewData {	// DebugView.hlsl'deki PushData
			float exposure, nearPlane, farPlane, orthographic;
		} m_debugViewData{};

		// Görünüm başına yeniden kullanılan geçici liste (her frame ayırmamak için).
		std::vector<DrawItem> m_drawItems;
		uint64_t m_viewFrame = 0;
		uint32_t m_viewIndex = 0;
	};
}
