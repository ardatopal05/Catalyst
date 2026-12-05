#pragma once
#include "Core/Base.h"
#include "Renderer/Atmosphere.h"
#include "Renderer/RenderGraph.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }
	class AssetManager;
	struct Environment;

	// Sahnenin gökyüzü ve gökyüzünden gelen ışık (IBL); SceneRenderer'ın parçası. Environment::sky'a göre:
	//   Color      : hiçbir şey (arka plan kameranın rengi, ortam ışığı tek renk)
	//   Atmosphere : fiziksel atmosfer (Atmosphere.hlsl). Geçirgenlik ve çoklu saçılma LUT'ları atmosfer değişince;
	//                gökyüzü görünümü LUT'u görünüm başına her frame ("SkyView"); arka plan "Sky" pass'inde
	//   Texture    : HDR panorama (equirectangular): arka plan doğrudan ondan
	//
	// Gökyüzünden gelen ışık: gökyüzü bir küpe çizilir ("SkyCaptureView" + "SkyCapture"; güneş diski hariç, o directional ışıkta), ondan
	// pürüzlülüğe göre bulanıklaştırılmış yansıma küpü ("SpecularFilter") ve yayılan ışığın küresel harmonikleri
	// ("DiffuseSH") hesaplanır (EnvironmentLighting.hlsl). Sonuçlar önbellekte (en fazla MaxProbes ortam: aynı frame'de
	// farklı sahneler); yalnızca gökyüzü değişince (güneşin yönü ya da ışığı, ayarlar, panorama) yeniden hesaplanır.
	class SkyRenderer {
	public:
		static constexpr uint32_t CaptureSize = 256;	// gökyüzü küpünün ve yansıma küpünün kenarı
		static constexpr uint32_t SpecularMips = 6;		// yansıma küpü: mip m = pürüzlülük m / 5 (SceneCommon.hlsli)
		static constexpr uint32_t SHCoefficients = 9;
		static constexpr uint32_t MaxProbes = 3;

		// Güneş: sahnedeki ilk aktif directional ışık.
		struct Sun {
			glm::vec3 direction{ 0.0f, 1.0f, 0.0f };	// güneşe doğru (normalize)
			glm::vec3 radiance{ 0.0f };				// atmosferin dışındaki ışığı ("1 = beyaz" ölçeğinde); 0 = güneş yok
		};

		// Bir görünümün gökyüzü (addPasses'in sonucu).
		struct ViewSky {
			bool background = false;			// addBackgroundPass bir şey çizer
			bool environmentLighting = false;	// yüzeyler gökyüzünden aydınlanır (yoksa Environment::ambientColor)
			RHI::TextureHandle specular;		// frame set'inin yansıma küpü (gökyüzü yoksa siyah)
			RHI::BufferHandle diffuseSH;		// frame set'inin küresel harmonikleri (gökyüzü yoksa 0)
			RGTexture specularTexture;			// graph'taki karşılıkları: aydınlatan pass'ler okur
			RGBuffer diffuseBuffer;
			RGTexture skyView;					// atmosfer: arka planın LUT'u
			RGTexture transmittance;			// atmosfer: geçirgenlik ve çoklu saçılma LUT'ları (hava perspektifi)
			RGTexture multiScattering;
			RGTexture equirect;					// panorama
			uint32_t equirectWidth = 0;
		};

		SkyRenderer(RHI::Device& device, AssetManager& assets, RHI::Format colorFormat, RHI::Format depthFormat);
		~SkyRenderer();
		SkyRenderer(const SkyRenderer&) = delete;
		SkyRenderer& operator=(const SkyRenderer&) = delete;

		// Görünümün gökyüzü pass'lerini graph'a ekler. altitudeKm: kameranın yüksekliği (Atmosphere::altitudeKm).
		// drawBackground false: arka plan çizilmez (ışık yine gökyüzünden).
		ViewSky addPasses(RenderGraph& graph, const Environment& environment, const Sun& sun, float altitudeKm, bool drawBackground);
		// Arka plan: opaklardan sonra, hiçbir şeyin çizilmediği piksellere. frameSet: SceneRenderer'ın frame set'i (set 0).
		void addBackgroundPass(RenderGraph& graph, const ViewSky& sky, RGTexture color, RGTexture depth, RHI::ResourceSetHandle frameSet);

		// Gökyüzü ışığı olmayan görünümlerin frame set'i için: siyah küp ve sıfır harmonikler.
		RHI::TextureHandle getDefaultSpecular() const { return m_blackCube; }
		RHI::BufferHandle getDefaultDiffuseSH() const { return m_zeroSH; }
		RHI::SamplerHandle getLinearSampler() const { return m_linearClamp; }
	private:
		struct ProbeKey {
			uint32_t mode = 0;
			uint64_t texture = 0;		// panoramanın texture handle'ı
			float haze = 0.0f, rotation = 0.0f, intensity = 0.0f;
			glm::vec3 sunDirection{ 0.0f };
			glm::vec3 sunRadiance{ 0.0f };
		};
		struct Probe {
			ProbeKey key;
			RHI::TextureHandle specular;	// küp, SpecularMips mip
			RHI::BufferHandle diffuseSH;	// SHCoefficients x float4
			RHI::ResourceSetHandle filterSets[SpecularMips];	// t0 gökyüzü küpü, u0 yansıma küpünün mip'i, u1 harmonikler
			uint64_t lastUsedFrame = 0;
			bool valid = false;
		};
		enum class SetKind : uint8_t { SkyView, CaptureTexture, BackgroundAtmosphere, BackgroundTexture };
		struct SetKey {
			uint64_t texture = 0;
			uint32_t mip = 0;
			SetKind kind = SetKind::SkyView;
			bool operator==(const SetKey&) const = default;
		};
		struct SetKeyHash {
			size_t operator()(const SetKey& key) const;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		static bool matches(const ProbeKey& a, const ProbeKey& b);
		Probe& acquireProbe(const ProbeKey& key);
		void destroyProbe(Probe& probe);
		void releaseUnused();
		RHI::ResourceSetHandle getSet(SetKind kind, RHI::TextureHandle texture, uint32_t mip = 0);

		RHI::Device& m_device;
		AssetManager& m_assets;
		RHI::SamplerHandle m_linearClamp, m_equirectSampler;
		RHI::ShaderHandle m_transmittanceShader, m_multiScatteringShader, m_skyViewShader, m_captureShader, m_captureTextureShader;
		RHI::ShaderHandle m_specularFilterShader, m_diffuseSHShader;
		RHI::ComputePipelineHandle m_transmittancePipeline, m_multiScatteringPipeline, m_skyViewPipeline, m_capturePipeline, m_captureTexturePipeline;
		RHI::ComputePipelineHandle m_specularFilterPipeline, m_diffuseSHPipeline;
		RHI::ShaderHandle m_backgroundShaders[2];		// [0] atmosfer, [1] panorama
		RHI::PipelineHandle m_backgroundPipelines[2];

		// Atmosferin LUT'ları (atmosfer değişince yeniden).
		RHI::TextureHandle m_transmittance, m_multiScattering;
		RHI::ResourceSetHandle m_transmittanceSet, m_multiScatteringSet;
		float m_lutHaze = -1.0f;	// LUT'ların hesaplandığı pus (< 0: hesaplanmadı)
		// Yer seviyesinden görülen gökyüzü (atmosfer): gökyüzü küpü bundan doldurulur.
		RHI::TextureHandle m_captureSkyView;
		RHI::ResourceSetHandle m_captureSkyViewSet;
		// Gökyüzü küpü (tam mip zinciri): yansıma ve harmoniklerin kaynağı. Atmosferde mip başına set.
		RHI::TextureHandle m_captureCube;
		uint32_t m_captureMips = 1;
		std::vector<RHI::ResourceSetHandle> m_captureSets;

		RHI::TextureHandle m_blackCube;
		RHI::BufferHandle m_zeroSH;
		std::vector<Probe> m_probes;
		std::unordered_map<SetKey, CachedSet, SetKeyHash> m_sets;
		uint32_t m_backendGeneration = 0;
		uint64_t m_frame = UINT64_MAX;
	};
}
