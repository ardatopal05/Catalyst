#pragma once
#include "Core/Base.h"
#include "Renderer/Atmosphere.h"
#include "Renderer/RenderGraph.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }
	class Scene;
	struct RenderView;

	// Sis ve hava perspektifi; SceneRenderer'ın parçası (Environment'ın sis ayarları). Shader tarafı: Fog.hlsli (uygulama),
	// Fog.hlsl (hacimsel sis), AerialPerspective.hlsl.
	//
	//   Hacimsel sis ("Işık huzmeleri" açıkken): kameraya hizalı ızgara (froxel; hücre ekranın TileSize x TileSize pikseli,
	//                SliceCount derinlik dilimi, VolumeDistance'a kadar; dilimler yakında sık). "FogScattering": her hücrenin
	//                yoğunluğu ve saçtığı ışık (güneş kaskatlı gölgesiyle, nokta ve spot ışıklar gölgeleriyle, ortam ışığı);
	//                örnek noktası her frame hücrenin içinde kayar ve önceki frame'in ızgarasıyla karışır (zamansal
	//                yumuşatma; ızgara görünümün adına bağlı, frame'den frame'e sürer). "FogIntegrate": kameradan uzağa birikim.
	//   Uzak sis   : hacmin ötesi (ya da hacim kapalıyken hepsi) analitik yükseklik sisi (gölgesiz).
	//   Hava perspektifi (Atmosfer gökyüzünde): "AerialPerspective" pass'i, ekrana hizalı 32x32x32 LUT.
	//   Uygulama   : "Fog" pass'i opaklara ve gökyüzüne (derinlikten), saydamlar kendi shader'larında.
	class CATALYST_API FogRenderer {
	public:
		static constexpr uint32_t TileSize = 8;
		static constexpr uint32_t SliceCount = 64;
		static constexpr float VolumeDistance = 100.0f;		// hacimsel sisin mesafesi (görüş derinliği, m); ötesi analitik
		static constexpr float SliceDistribution = 25.0f;	// dilimler: derinlik = D / k ((1 + k)^s - 1); büyük = yakında daha sık
		static constexpr float HistoryWeight = 0.9f;		// önceki frame'in payı
		static constexpr uint32_t AerialPerspectiveSize = 32;	// LUT: 32 x 32 x 32 dilim
		static constexpr RHI::Format VolumeFormat = RHI::Format::R16G16B16A16_Float;

		// SceneCommon.hlsli'deki Frame'in sis alanları (u_FogDensity'den sonuna kadar).
		struct FogUniforms {
			glm::vec4 density{ 0.0f };				// x: yoğunluk (1/m), y: sis yüksekliği, z: 1 / incelme mesafesi, w: faz g'si
			glm::vec4 color{ 0.0f };				// rgb: sisin rengi (linear), w: 1 = sis açık
			glm::vec4 volume{ 0.0f };				// x: hacmin mesafesi (0: yok), y: dilim sabiti, z: 1 / log2(1 + y x), w: dilim sayısı
			glm::vec4 aerialPerspective{ 0.0f };	// x: 1 = açık, y: LUT'un mesafesi, z: dilim sayısı
			glm::vec4 viewportSize{ 0.0f };			// xy: boyut, zw: 1 / boyut
			glm::vec4 cameraPlanes{ 0.0f };			// x: yakın, y: uzak, z: 1 = dik izdüşüm
		};

		FogRenderer(RHI::Device& device, RHI::Format colorFormat);
		~FogRenderer();
		FogRenderer(const FogRenderer&) = delete;
		FogRenderer& operator=(const FogRenderer&) = delete;

		// Görünümün sis verisi (frame buffer'ı yazılmadan önce). atmosphereSky: gökyüzü Atmosfer (hava perspektifi onunla).
		void prepare(const Scene& scene, const RenderView& view, bool atmosphereSky, FogUniforms& uniforms);

		using SetFunction = std::function<RHI::ResourceSetHandle(RGContext&)>;
		struct PassInputs {
			SetFunction shadowFrameSet;			// ızgaranın ışığı: frame set'i, gerçek gölge haritalarıyla (sis hacimleri boş)
			RHI::ResourceSetHandle frameSet;	// diğer pass'ler: frame set'i (boş haritalar)
			RGTexture shadowCascades, shadowAtlas;
			RGBuffer skyDiffuse;				// ortam ışığı (küresel harmonikler)
			// Hava perspektifi: atmosferin LUT'ları (SkyRenderer) ve güneş.
			RGTexture transmittance, multiScattering;
			AtmosphereParams atmosphere{};
			glm::vec3 sunDirection{ 0.0f, 1.0f, 0.0f };	// güneşe doğru
			glm::vec3 sunIlluminance{ 0.0f };			// π x güneşin ışığı (atmosferin dışında) x gökyüzü parlaklığı
			float altitudeKm = 0.0f;
		};
		// Bir görünümün sis hacimleri (geçersizse yok: frame set'inde boş hacim).
		struct ViewFog {
			RGTexture volume;				// "FogVolume": birikmiş ışık ve geçirgenlik
			RGTexture aerialPerspective;	// "AerialPerspective"
			bool apply = false;				// "Fog" pass'i gerekli (sis ya da hava perspektifi açık)
		};
		ViewFog addPasses(RenderGraph& graph, const PassInputs& inputs);
		// Opaklara ve gökyüzüne (opaklardan ve gökyüzünden sonra, saydamlardan önce). litFrameSet: sis hacimleriyle frame set'i.
		void addApplyPass(RenderGraph& graph, const ViewFog& fog, RGTexture color, RGTexture depth, const SetFunction& litFrameSet,
			std::initializer_list<RGTexture> frameTextures, RGBuffer frameBuffer);

		RHI::TextureHandle getDefaultVolume() const { return m_defaultVolume; }

		// Yardımcılar (shader'larla aynı; testler için açık).
		// Hacmin derinlik dilimleri: görüş derinliği <-> [0, 1] (distance: hacmin mesafesi).
		static float sliceCoordinate(float viewDepth, float distance);
		static float sliceDepth(float coordinate, float distance);
		// Yükseklik sisi: y'deki yoğunluk ve ışın boyunca [t0, t1] arasının optik derinliği (y0 başlangıcın yüksekliği,
		// v yönün y bileşeni; yön normalize).
		static float densityAt(float density, float height, float falloff, float y);
		static float heightFogOpticalDepth(float density, float height, float falloff, float y0, float v, float t0, float t1);
		// Zamansal yumuşatmanın kayması (frame sırası -> hücre içinde -0.5 .. 0.5; Halton 2, 3, 5).
		static glm::vec3 jitter(uint32_t frame);
	private:
		// Fog.hlsl'deki FogPush ile aynı düzen.
		struct FogPush {
			glm::mat4 previousViewProjection{ 1.0f };
			glm::vec4 previousCamera{ 0.0f };
			glm::vec4 previousForward{ 0.0f };
			glm::vec4 jitter{ 0.0f };
			glm::uvec4 grid{ 0u };
		};
		// Görünümün ızgarası (görünümün adıyla): iki hacim, sırayla biri yazılır, diğeri önceki frame.
		struct ViewState {
			std::string name;
			const Scene* scene = nullptr;
			RHI::TextureHandle volumes[2];
			RHI::ResourceSetHandle sets[2];	// [i]: volumes[i]'ye yazar, diğerinden okur
			uint32_t width = 0, height = 0;
			uint32_t current = 0;			// son yazılan
			glm::mat4 viewProjection{ 1.0f };
			glm::vec3 position{ 0.0f }, forward{ 0.0f, 0.0f, -1.0f };
			glm::vec4 settings[3]{};		// ayarlar değişince geçmiş atılır
			uint64_t lastFrame = UINT64_MAX;
			uint32_t frameCount = 0;
			bool valid = false;				// volumes[current] geçerli
		};
		enum class SetKind : uint8_t { Integrate, AerialPerspective, Apply };
		struct SetKey {
			uint64_t a = 0, b = 0, c = 0;
			SetKind kind = SetKind::Integrate;
			bool operator==(const SetKey&) const = default;
		};
		struct SetKeyHash {
			size_t operator()(const SetKey& key) const;
		};
		struct CachedSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};
		ViewState& getState(const char* name);
		void destroyState(ViewState& state);
		void releaseUnused();
		RHI::ResourceSetHandle getSet(SetKind kind, RHI::TextureHandle a, RHI::TextureHandle b = {}, RHI::TextureHandle c = {});

		RHI::Device& m_device;
		RHI::ShaderHandle m_scatteringShader, m_integrateShader, m_aerialShader, m_applyShader;
		RHI::ComputePipelineHandle m_scatteringPipeline, m_integratePipeline, m_aerialPipeline;
		RHI::PipelineHandle m_applyPipeline;
		RHI::TextureHandle m_defaultVolume;
		std::vector<ViewState> m_states;
		std::unordered_map<SetKey, CachedSet, SetKeyHash> m_sets;
		uint32_t m_backendGeneration = 0;
		uint64_t m_releasedFrame = UINT64_MAX;

		// prepare'ın sonucu (addPasses kullanır).
		bool m_fog = false, m_volumetric = false, m_aerial = false;
		ViewState* m_state = nullptr;
		FogPush m_push;
		float m_aerialDistance = 0.0f;
		float m_aerialScale = 0.0f;	// sahnenin bir metresi kaç km atmosfer
	};
}
