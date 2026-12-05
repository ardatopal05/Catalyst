#pragma once
#include "Core/Base.h"
#include "Renderer/FogRenderer.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/RenderGraph.h"
#include "Renderer/ShadowRenderer.h"
#include "Renderer/SkyRenderer.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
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
	struct Environment;

	struct SceneRenderSettings {
		bool wireframe = false;
		bool debugDraw = true;			// RenderView::debugDraw açık görünümlerde
		bool frustumCulling = true;
		bool showShadowCascades = false;	// debug: yüzeyler directional gölgenin kaskatına göre renklenir
	};

	// Son çizilen görünümün sayıları (debug paneli).
	struct SceneRenderStats {
		uint32_t renderers = 0;		// aktif MeshRenderer'lar ve SkinnedMeshRenderer'lar
		uint32_t culled = 0;		// kameranın görüş hacminin dışında kalanlar
		uint32_t loading = 0;		// mesh'i henüz yüklenmemiş olanlar
		uint32_t drawCalls = 0;
		uint32_t lights = 0;		// directional dahil
		uint32_t shadowDrawCalls = 0;	// gölge haritalarının çizimleri
	};

	// Sahneyi kendisi okuyan renderer (roadmap 5.5): kullanıcı çizim çağrısı yapmaz; sahnedeki her aktif
	// MeshRenderer, Light ve Camera'dan çizim kendiliğinden çıkar. Mesh ve materyaller asset'tir (roadmap 6.3):
	// MeshRenderer'daki referanslar AssetManager'dan çözülür; pipeline'lar materyalin shader'ına göre kurulur.
	//
	//   extract : sahneden render verisi (dünya matrisleri, mesh/materyal, ışıklar)
	//   prepare : frustum culling, opak / saydam ayrımı, sıralama (opaklar durum + önden arkaya, saydamlar arkadan öne)
	//   submit  : RHI komutları (PBR, bir directional + MaxLocalLights nokta/spot ışık + gökyüzünden gelen ışık)
	//
	// Her görünüm bir render graph'tır (Renderer/RenderGraph.h): (gökyüzü: SkyRenderer'ın LUT ve ışık pass'leri) -> (gölgeler:
	// ShadowRenderer'ın "ShadowCascade0..3" ve "ShadowAtlas" pass'leri) -> (sis: FogRenderer'ın "FogScattering", "FogIntegrate" ve
	// "AerialPerspective" pass'leri) -> "Opaque" -> "Sky" (arka plan) -> "Fog" (opaklara ve gökyüzüne sis) -> "Transparent" -> ("LuminanceHistogram" ->
	// "AutoExposure": otomatik pozlama) -> "Overlays" (debug çizgileri, dünyadaki arayüz) -> "Composite" (pozlama, ton
	// eşleme, sRGB ve dithering -> görünümün çıktısı). Ara texture'lar (SceneColor, SceneDepth) graph'ın havuzundan gelir;
	// görünümler ve frame'ler arasında paylaşılır. Otomatik pozlamanın durumu görünümün adına bağlı kalıcı bir buffer'dadır
	// (göz uyumu frame'den frame'e sürer). Derinlik reverse-Z'dir (temizleme 0, karşılaştırma Greater).
	// RenderView::debugTexture ile çıktıya bir ara texture gösterilir (SceneColor, SceneDepth, SceneNormals).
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

		// Görünümün son pozlaması (editörün Işıklandırma paneli). Otomatikte GPU'dan birkaç frame gecikmeyle okunur.
		struct ViewExposure {
			float ev = 0.0f;				// uygulanan pozlama (EV; telafi dahil)
			float targetEV = 0.0f;			// uyumun hedefi
			float averageLuminance = 0.0f;	// sahnenin ortalama parlaklığı (pozlamadan önce)
			bool automatic = false;
		};
		// Görünüm bu adla son birkaç saniyede çizilmediyse false.
		bool getViewExposure(std::string_view viewName, ViewExposure& exposure) const;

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
			glm::vec4 parameters;	// x: cos(iç yarım açı), y: gölgenin sırası + 1 (0: gölgesiz)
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
			glm::mat4 inverseViewProjection;
			glm::vec4 sunDirection;		// xyz: güneşe doğru, w: cos(güneş diskinin yarıçapı)
			glm::vec4 sunDiskRadiance;	// rgb
			glm::vec4 skyParams;		// x: gökyüzü modu, y: panoramanın dönüşü (radyan), z: parlaklık, w: 1 = ışık gökyüzünden
			glm::vec4 skyExtra;			// x: kameranın yüksekliği (km), y: panoramanın genişliği
			glm::vec4 cameraForward;	// xyz
			ShadowRenderer::ShadowUniforms shadows;
			FogRenderer::FogUniforms fog;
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
		// Işıklar; sun: ilk directional ışık (atmosferden geçmeden önceki ışığı). Gölgeli ışıklar m_shadowLocals ve
		// m_directionalShadow'a.
		void extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms, SkyRenderer::Sun& sun);
		// Gökyüzüyle ilgili frame verisi (güneş diski, ayarlar) ve atmosferde güneşin ışığının rengi.
		void applySky(const Environment& environment, const RenderView& view, const SkyRenderer::Sun& sun, FrameUniforms& uniforms);
		// collectCasters: gölge atanlar da (kameranın görüşünden bağımsız) ShadowRenderer'a.
		void extractDrawItems(Scene& scene, const RenderView& view, bool collectCasters);
		void drawDebugLines(RHI::CommandList& commandList);
		enum class DrawMode : uint8_t { Lit, EntityId, Normals };
		void submitDrawItems(RHI::CommandList& commandList, size_t begin, size_t end, DrawMode mode);
		// Debug görünümü: texture'ın biçimine göre DebugView.hlsl'in bir giriş noktası.
		enum class DebugViewMode : uint8_t { Color, UNorm, Depth, Volume };
		RHI::PipelineHandle getDebugViewPipeline(DebugViewMode mode, RHI::Format format);
		// Graph pass'lerinin resource set'leri (önbellekli: texture/buffer'lar havuzdan geldiğinden çoğu frame aynı).
		// Frame: texture = yansıma küpü, first = frame buffer'ı, second = küresel harmonikler, cascades/atlas = gölge
		// haritaları (geçersizse boş haritalar), fog/aerial = sis hacmi ve hava perspektifi (geçersizse boş hacim).
		enum class SetKind : uint8_t { Composite, DebugColor, DebugUNorm, DebugDepth, DebugVolume, Histogram, Adapt, Frame };
		RHI::ResourceSetHandle getResourceSet(SetKind kind, RHI::TextureHandle texture, RHI::BufferHandle first = {}, RHI::BufferHandle second = {},
			RHI::TextureHandle cascades = {}, RHI::TextureHandle atlas = {}, RHI::TextureHandle fog = {}, RHI::TextureHandle aerial = {});
		// Görünüm başına pozlama durumu (görünümün adıyla). GPU buffer'ları ilk otomatik pozlamada oluşturulur.
		struct ExposureState {
			std::string name;
			RHI::BufferHandle buffer;	// Exposure.hlsl: float4 (çarpan, EV, hedef EV, ortalama log2 parlaklık)
			RHI::BufferHandle readback[RHI::MaxFramesInFlight];
			uint64_t readbackFrame[RHI::MaxFramesInFlight];
			std::chrono::steady_clock::time_point lastUpdate;
			uint64_t lastUsedFrame = 0;
			bool adapted = false;		// GPU'daki değer geçerli: sonraki frame'ler ondan uyum sağlar
			ViewExposure last;
		};
		ExposureState& getExposureState(const char* name);
		void releaseUnusedExposureStates();
		bool beginView(const char* what);
		void storeGraphReport(const char* name);

		RHI::Device& m_device;
		AssetManager& m_assets;
		std::unique_ptr<UIRenderer> m_ui;
		std::unique_ptr<SkyRenderer> m_sky;
		std::unique_ptr<ShadowRenderer> m_shadows;
		std::unique_ptr<FogRenderer> m_fog;
		// Gölgesiz görünümlerin frame set'i için boş (1x1, derinlik 1) haritalar ve gölgelerin karşılaştırma sampler'ı.
		RHI::TextureHandle m_defaultCascades, m_defaultAtlas;
		RHI::SamplerHandle m_shadowSampler;
		std::vector<ShadowRenderer::LocalLight> m_shadowLocals;
		std::vector<uint32_t> m_shadowLightSlots;	// m_shadowLocals[i]'nin FrameUniforms::lights'taki yeri
		ShadowRenderer::DirectionalLight m_directionalShadow;
		bool m_hasDirectionalShadow = false;
		SceneRenderSettings m_settings;
		SceneRenderStats m_stats;

		RHI::ShaderHandle m_debugShader, m_compositeShader, m_normalsShader, m_normalsSkinnedShader;
		RHI::ShaderHandle m_debugViewShaders[4];	// DebugViewMode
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
		RHI::ShaderHandle m_histogramShader, m_adaptShader;
		RHI::ComputePipelineHandle m_histogramPipeline, m_adaptPipeline;
		RHI::BufferHandle m_unitExposure;	// sabit pozlamada Composite'in okuduğu (çarpan 1)
		std::vector<ExposureState> m_exposureStates;
		// BRDF tablosu (BrdfLut.hlsl): frame set'inde, Lit okur. GPU'da üretilir: cihaz her kurulunca yeniden.
		RHI::TextureHandle m_brdfLut;
		RHI::ShaderHandle m_brdfLutShader;
		RHI::ComputePipelineHandle m_brdfLutPipeline;
		RHI::ResourceSetHandle m_brdfLutSet;
		uint32_t m_backendGeneration = 0;	// içeriği üretilen cihaz (RHI::Device::getBackendGeneration)

		// Frame verisi: frame yuvası x görünüm başına ayrı buffer (GPU önceki frame'i okurken üzerine yazılmasın). Set'i
		// görünümün gökyüzü ışığıyla birlikte (SetKind::Frame).
		RHI::BufferHandle m_frameBuffers[RHI::MaxFramesInFlight][MaxViewsPerFrame];

		RHI::BufferHandle m_debugVertexBuffers[RHI::MaxFramesInFlight];
		uint64_t m_debugVertexCapacity[RHI::MaxFramesInFlight]{};
		uint64_t m_debugUploadedFrame = 0;
		uint32_t m_debugVertexCount = 0;

		struct SetKey {
			uint64_t texture = 0, first = 0, second = 0, cascades = 0, atlas = 0, fog = 0, aerial = 0;
			SetKind kind = SetKind::Composite;
			bool operator==(const SetKey&) const = default;
		};
		struct SetKeyHash {
			size_t operator()(const SetKey& key) const;
		};
		std::unordered_map<SetKey, CachedSet, SetKeyHash> m_resourceSets;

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
