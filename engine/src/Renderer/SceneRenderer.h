#pragma once
#include "Core/Base.h"
#include "Renderer/GpuMaterial.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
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
	// Kullanım (frame başına en fazla MaxViewsPerFrame görünüm):
	//   renderer.render(cmd, scene, RenderView::fromEntity(target, camera));
	//   renderer.composite(cmd, target.getColor(), displayTexture);   // displayTexture geçersizse swapchain'e
	// Global/statik durum yok: aynı frame'de aynı ya da farklı sahnelerden birden fazla görünüm çizilebilir.
	class CATALYST_API SceneRenderer {
	public:
		static constexpr RHI::Format ColorFormat = RHI::Format::R16G16B16A16_Float;	// linear HDR
		static constexpr RHI::Format DepthFormat = RHI::Format::D32_Float;
		static constexpr uint32_t MaxViewsPerFrame = 4;
		static constexpr uint32_t MaxLocalLights = 16;	// nokta + spot (en yakınlar); Faz 10'da clustered forward
		static constexpr uint32_t MaxJoints = 256;		// skin'li mesh başına eklem (Lit.hlsl'deki MaxJoints)

		SceneRenderer(RHI::Device& device, AssetManager& assets);
		~SceneRenderer();
		SceneRenderer(const SceneRenderer&) = delete;
		SceneRenderer& operator=(const SceneRenderer&) = delete;

		SceneRenderSettings& getSettings() { return m_settings; }
		const SceneRenderStats& getLastStats() const { return m_stats; }

		// Sahneyi view.target'a çizer (önce sahnenin dünya matrislerini günceller).
		void render(RHI::CommandList& commandList, Scene& scene, const RenderView& view);

		// HDR kaynağı UNorm bir hedefe kopyalar: pozlama + linear -> sRGB. output geçersizse swapchain'e.
		void composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output = {});

		// Editör (fareyle seçme, roadmap 7.4): görünümdeki nesneler kendi entity kimliklerini (entt handle + 1; 0 boş)
		// R32_UInt renk + derinlikli bir hedefe yazar. Bir görünüm yuvası kullanır (MaxViewsPerFrame). Sonuç
		// SceneHost::makeEntity(scene, id - 1) ile entity'ye çevrilir.
		static constexpr RHI::Format EntityIdFormat = RHI::Format::R32_UInt;
		void renderEntityIds(RHI::CommandList& commandList, Scene& scene, const RenderView& view);

		// Oyun arayüzü: ekran canvas'larını output'un (composite'in çıktısı) üstüne çizer. screenSize: arayüzün yerleşim
		// boyutu (oyun görüntüsü); screenToTarget: ekran pikseli -> hedef pikseli (editörün arayüz görünümünde kaydırma ve
		// yakınlaştırma). Dünya canvas'ları render() içinde, sahneyle birlikte çizilir.
		void renderUI(RHI::CommandList& commandList, Scene& scene, RHI::TextureHandle output, glm::vec2 screenSize,
			const glm::mat3& screenToTarget = glm::mat3(1.0f));
		UIRenderer& getUIRenderer() { return *m_ui; }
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
		RHI::ResourceSetHandle getCompositeResourceSet(RHI::TextureHandle source);
		void extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms);
		void extractDrawItems(Scene& scene, const RenderView& view);
		void drawDebugLines(RHI::CommandList& commandList);

		RHI::Device& m_device;
		AssetManager& m_assets;
		std::unique_ptr<UIRenderer> m_ui;
		SceneRenderSettings m_settings;
		SceneRenderStats m_stats;

		RHI::ShaderHandle m_debugShader, m_compositeShader;
		std::unordered_map<uint64_t, RHI::PipelineHandle> m_materialPipelines;
		RHI::PipelineHandle m_debugPipeline;
		RHI::ShaderHandle m_entityIdShader, m_entityIdSkinnedShader;
		RHI::PipelineHandle m_entityIdPipelines[2];	// [0] arka yüzler kırpılır, [1] iki taraflı
		RHI::PipelineHandle m_entityIdSkinnedPipelines[2];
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

		std::unordered_map<uint64_t, CachedSet> m_compositeSets;

		// Görünüm başına yeniden kullanılan geçici liste (her frame ayırmamak için).
		std::vector<DrawItem> m_drawItems;
		uint64_t m_viewFrame = 0;
		uint32_t m_viewIndex = 0;
		bool m_formatWarningShown = false;
	};
}
