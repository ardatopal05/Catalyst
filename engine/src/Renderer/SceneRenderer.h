#pragma once
#include "Core/Base.h"
#include "Renderer/Material.h"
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
	class Scene;
	struct Mesh;
	struct Submesh;
	struct RenderView;

	struct SceneRenderSettings {
		bool wireframe = false;
		bool debugDraw = true;			// RenderView::debugDraw açık görünümlerde
		bool frustumCulling = true;
		float exposure = 1.0f;
	};

	// Son çizilen görünümün sayıları (debug paneli).
	struct SceneRenderStats {
		uint32_t renderers = 0;		// aktif MeshRenderer'lar
		uint32_t culled = 0;		// kameranın görüş hacminin dışında kalanlar
		uint32_t drawCalls = 0;
		uint32_t lights = 0;		// directional dahil
	};

	// Sahneyi kendisi okuyan renderer (roadmap 5.5): kullanıcı çizim çağrısı yapmaz; sahnedeki her aktif
	// MeshRenderer, Light ve Camera'dan çizim kendiliğinden çıkar.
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

		explicit SceneRenderer(RHI::Device& device);
		~SceneRenderer();
		SceneRenderer(const SceneRenderer&) = delete;
		SceneRenderer& operator=(const SceneRenderer&) = delete;

		SceneRenderSettings& getSettings() { return m_settings; }
		const SceneRenderStats& getLastStats() const { return m_stats; }
		const MaterialDefaults& getMaterialDefaults() const { return m_materialDefaults; }
		RHI::TextureHandle getMissingTexture() const { return m_missingTexture; }
		RHI::TextureHandle getWhiteTexture() const { return m_whiteTexture; }
		// Materyali olmayan MeshRenderer'lar bununla çizilir.
		const Material& getDefaultMaterial() const { return m_defaultMaterial; }

		// Sahneyi view.target'a çizer (önce sahnenin dünya matrislerini günceller).
		void render(RHI::CommandList& commandList, Scene& scene, const RenderView& view);

		// HDR kaynağı UNorm bir hedefe kopyalar: pozlama + linear -> sRGB. output geçersizse swapchain'e.
		void composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output = {});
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
			const Mesh* mesh;
			const Submesh* submesh;
			const Material* material;
			const glm::mat4* world;
			const glm::mat4* normalMatrix;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		void createPipelines();
		RHI::PipelineHandle getCompositePipeline(RHI::Format format);
		RHI::ResourceSetHandle getCompositeResourceSet(RHI::TextureHandle source);
		void extractLights(Scene& scene, const RenderView& view, FrameUniforms& uniforms);
		void extractDrawItems(Scene& scene, const RenderView& view);
		void drawDebugLines(RHI::CommandList& commandList);

		RHI::Device& m_device;
		SceneRenderSettings m_settings;
		SceneRenderStats m_stats;

		RHI::ShaderHandle m_litShader, m_debugShader, m_compositeShader;
		RHI::PipelineHandle m_litPipelines[2][2];	// [çift taraflı][wireframe]
		RHI::PipelineHandle m_debugPipeline;
		std::unordered_map<RHI::Format, RHI::PipelineHandle> m_compositePipelines;

		RHI::TextureHandle m_whiteTexture, m_flatNormalTexture, m_missingTexture;
		RHI::SamplerHandle m_materialSampler, m_compositeSampler;
		MaterialDefaults m_materialDefaults;
		Material m_defaultMaterial;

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
