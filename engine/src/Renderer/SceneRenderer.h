#pragma once
#include "Core/Base.h"
#include "Renderer/Material.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <unordered_map>

namespace Catalyst {
	namespace RHI {
		class CommandList;
		class Device;
	}
	struct Camera;
	struct Mesh;
	struct Submesh;
	struct Transform;
	class RenderTarget;

	struct DirectionalLight {
		glm::vec3 direction{ -0.35f, -1.0f, -0.45f };	// ışığın gittiği yön
		glm::vec3 color{ 1.0f, 0.97f, 0.92f };			// sRGB
		float intensity = 2.5f;
	};

	// Sahnenin aydınlatma ortamı. Renkler sRGB'dir (renk seçicilerinde görünen değer); shader'a linear gider.
	struct SceneEnvironment {
		DirectionalLight light;
		glm::vec3 ambientColor{ 0.42f, 0.46f, 0.52f };
		float ambientIntensity = 0.35f;
		glm::vec3 clearColor{ 0.36f, 0.42f, 0.5f };
	};

	struct SceneRenderSettings {
		bool wireframe = false;
		bool debugDraw = true;
		float exposure = 1.0f;
	};

	// Faz 3'ün geçici sahne renderer'ı: anlık (immediate) API ile mesh'leri bir HDR render target'a Blinn-Phong ile
	// çizer, debug çizgilerini ekler ve sonucu ekrana uygun formata kopyalar (composite). Faz 5'te Scene'den
	// beslenen SceneRenderer'a, Faz 10'da render graph'a evrilecek.
	//
	// Kullanım (frame başına en fazla MaxViewsPerFrame görünüm):
	//   beginScene(cmd, target, camera, cameraTransform, environment); submit(...)*; endScene();
	//   composite(cmd, target.getColor(), displayTexture);   // displayTexture geçersizse swapchain'e
	class CATALYST_API SceneRenderer {
	public:
		static constexpr RHI::Format ColorFormat = RHI::Format::R16G16B16A16_Float;	// linear HDR
		static constexpr RHI::Format DepthFormat = RHI::Format::D32_Float;
		static constexpr uint32_t MaxViewsPerFrame = 4;

		explicit SceneRenderer(RHI::Device& device);
		~SceneRenderer();
		SceneRenderer(const SceneRenderer&) = delete;
		SceneRenderer& operator=(const SceneRenderer&) = delete;

		SceneRenderSettings& getSettings() { return m_settings; }
		const MaterialDefaults& getMaterialDefaults() const { return m_materialDefaults; }
		RHI::TextureHandle getMissingTexture() const { return m_missingTexture; }
		RHI::TextureHandle getWhiteTexture() const { return m_whiteTexture; }

		// target: ColorFormat + DepthFormat'lı bir RenderTarget. Görüntünün en-boy oranı hedeften alınır.
		void beginScene(RHI::CommandList& commandList, const RenderTarget& target, const Camera& camera, const Transform& cameraTransform,
			const SceneEnvironment& environment);
		void submit(const Mesh& mesh, const Submesh& submesh, const Material& material, const glm::mat4& transform);
		// Her submesh, materials[submesh.materialIndex] ile çizilir.
		void submit(const Mesh& mesh, std::span<const Material> materials, const glm::mat4& transform);
		void endScene();

		// HDR kaynağı UNorm bir hedefe kopyalar: pozlama + linear -> sRGB. output geçersizse swapchain'e.
		void composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output = {});
	private:
		struct FrameUniforms {
			glm::mat4 viewProjection;
			glm::vec4 cameraPosition;
			glm::vec4 lightDirection;
			glm::vec4 lightColor;
			glm::vec4 ambientColor;
		};
		struct ObjectData {
			glm::mat4 model;
			glm::mat4 normalMatrix;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		void createPipelines();
		RHI::PipelineHandle getCompositePipeline(RHI::Format format);
		RHI::ResourceSetHandle getCompositeResourceSet(RHI::TextureHandle source);
		void drawDebugLines();

		RHI::Device& m_device;
		SceneRenderSettings m_settings;

		RHI::ShaderHandle m_litShader, m_debugShader, m_compositeShader;
		RHI::PipelineHandle m_litPipelines[2][2];	// [çift taraflı][wireframe]
		RHI::PipelineHandle m_debugPipeline;
		std::unordered_map<RHI::Format, RHI::PipelineHandle> m_compositePipelines;

		RHI::TextureHandle m_whiteTexture, m_flatNormalTexture, m_missingTexture;
		RHI::SamplerHandle m_materialSampler, m_compositeSampler;
		MaterialDefaults m_materialDefaults;

		// Frame verisi: frame yuvası x görünüm başına ayrı buffer (GPU önceki frame'i okurken üzerine yazılmasın).
		RHI::BufferHandle m_frameBuffers[RHI::MaxFramesInFlight][MaxViewsPerFrame];
		RHI::ResourceSetHandle m_frameSets[RHI::MaxFramesInFlight][MaxViewsPerFrame];

		RHI::BufferHandle m_debugVertexBuffers[RHI::MaxFramesInFlight];
		uint64_t m_debugVertexCapacity[RHI::MaxFramesInFlight]{};
		uint64_t m_debugUploadedFrame = 0;
		uint32_t m_debugVertexCount = 0;

		std::unordered_map<uint64_t, CachedSet> m_compositeSets;

		// Geçerli sahne
		RHI::CommandList* m_commandList = nullptr;
		uint64_t m_viewFrame = 0;
		uint32_t m_viewIndex = 0;
		RHI::PipelineHandle m_boundPipeline;
		RHI::ResourceSetHandle m_boundMaterial;
		bool m_formatWarningShown = false;
	};
}
