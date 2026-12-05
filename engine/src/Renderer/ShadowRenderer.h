#pragma once
#include "Core/Base.h"
#include "Renderer/GpuMesh.h"
#include "Renderer/RenderGraph.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace Catalyst {
	namespace RHI {
		class CommandList;
		class Device;
	}
	class AssetManager;
	class GpuMaterial;
	struct RenderView;

	// Gölgeler; SceneRenderer'ın parçası. Haritalar standart derinlikte (yakın 0, uzak 1), D32.
	//
	//   Directional : 4 kaskat (cascaded shadow maps), kameranın görüşü gölge mesafesine kadar dilimlere bölünür (yakında
	//                 sık, uzakta seyrek). Her dilim bir küreyle sarılır: haritanın boyutu kamera dönünce değişmez, merkezi
	//                 texel adımlarına oturtulur (kamera hareket edince kenarlar titremez). Kaskatlar arasında yumuşak geçiş,
	//                 gölge mesafesinin sonunda sönme. "ShadowCascade0..3" pass'leri, "ShadowCascades" dizisinin katmanlarına.
	//   Spot/point  : tek bir gölge atlası ("ShadowAtlas" pass'i): spot için bir, point için altı (küpün yüzleri) kare.
	//                 Kare boyutu ışığın ayarından; atlas dolarsa uzaktaki ışıklarınki yarıya iner. Her karenin kenarında
	//                 filtre için pay bırakılır (görüş açısı biraz geniş).
	//
	// Gölge atanlar (castShadows açık, saydam olmayan) kameranın görüşünden bağımsız toplanır; her harita kendi hacmine göre
	// eler. Okuma: Shadows.hlsli.
	class CATALYST_API ShadowRenderer {
	public:
		static constexpr RHI::Format DepthFormat = RHI::Format::D32_Float;
		static constexpr uint32_t CascadeCount = 4;			// SceneCommon.hlsli: ShadowCascadeCount
		static constexpr uint32_t MaxLocalShadows = 16;		// SceneCommon.hlsli: MaxLocalShadows
		static constexpr uint32_t MaxAtlasSize = 4096;
		static constexpr uint32_t MinAtlasSize = 1024;
		static constexpr uint32_t MinTileSize = 128;
		static constexpr float SplitLambda = 0.75f;			// dilimler: 0 eşit aralıklı, 1 logaritmik
		static constexpr float CascadeBlend = 0.15f;		// kaskatın son %15'inde bir sonrakine geçiş
		static constexpr float TileMargin = 4.5f;			// atlas karesinin her kenarındaki pay (texel; filtrenin yarıçapı)

		// SceneCommon.hlsli'deki `struct LocalShadow` ile aynı düzen.
		struct LocalShadowData {
			glm::mat4 matrices[6];
			glm::vec4 rects[6];
			glm::vec4 params;	// x: güç, y: bias, z: normal bias, w: ışıktan 1 birim uzakta bir texel'in dünya boyutu
			glm::vec4 extra;	// x: 0 spot, 1 point
		};
		// SceneCommon.hlsli'deki Frame'in gölge alanları (u_CascadeMatrices'ten sonuna kadar).
		struct ShadowUniforms {
			glm::mat4 cascadeMatrices[CascadeCount];
			glm::vec4 cascadeSplits;
			glm::vec4 cascadeTexelSizes;
			glm::vec4 directional;	// x: güç (0: gölge yok), y: bias, z: normal bias, w: haritanın kenarı
			glm::vec4 options;		// x: gölgenin bittiği derinlik, y: sönmenin başladığı derinlik, z: geçiş payı, w: kaskatları renklendir
			glm::vec4 atlas;		// x: atlasın kenarı, y: 1 / kenar
			LocalShadowData locals[MaxLocalShadows];
		};

		struct DirectionalLight {
			glm::vec3 direction{ 0.0f, -1.0f, 0.0f };	// ışığın gittiği yön (normalize)
			float strength = 1.0f, bias = 1.0f, normalBias = 1.0f;
			float distance = 80.0f;						// gölgenin kameradan en uzak mesafesi
			uint32_t resolution = 2048;
		};
		struct LocalLight {
			glm::vec3 position{ 0.0f };
			glm::vec3 direction{ 0.0f, 0.0f, -1.0f };	// spot'un yönü
			float range = 10.0f;
			float halfAngle = 0.0f;						// spot: dış yarım açı (radyan); point: 0
			bool spot = false;
			float strength = 1.0f, bias = 1.0f, normalBias = 1.0f;
			uint32_t resolution = 512;					// kare boyutu (atlas dolarsa küçülür)
			float priority = 0.0f;						// küçük olan önemli (kameraya uzaklığın karesi)
			int32_t shadowIndex = -1;					// prepare'ın sonucu: u_LocalShadows'taki sırası (-1: gölgesiz)
		};

		ShadowRenderer(RHI::Device& device, AssetManager& assets);
		~ShadowRenderer();
		ShadowRenderer(const ShadowRenderer&) = delete;
		ShadowRenderer& operator=(const ShadowRenderer&) = delete;

		// Görünümün gölge atanları (her görünümde baştan). bounds geçersizse her haritaya çizilir. skin: skin'li mesh'in
		// eklemleri (set 2; world kullanılmaz).
		void clearCasters() { m_casters.clear(); }
		void addCaster(const GpuMesh& mesh, const Submesh& submesh, const GpuMaterial& material, const glm::mat4& world,
			RHI::ResourceSetHandle skin, const AABB& bounds);

		// Haritaların matrisleri ve çizim listeleri; uniforms'u doldurur. directional nullptr: directional gölge yok.
		// locals: öncelik sırası önemsiz; shadowIndex'leri yazılır.
		void prepare(const RenderView& view, const DirectionalLight* directional, std::span<LocalLight> locals, bool showCascades,
			ShadowUniforms& uniforms);
		struct ViewShadows {
			RGTexture cascades;	// geçersiz: directional gölge yok
			RGTexture atlas;	// geçersiz: spot/point gölge yok
		};
		ViewShadows addPasses(RenderGraph& graph);
		uint32_t getDrawCalls() const { return m_drawCalls; }

		// Yardımcılar (testler için açık).
		// Dilimlerin uzak sınırları (görüş derinliği): eşit aralıklı ve logaritmik bölmenin lambda ile karışımı.
		static void computeSplits(float nearPlane, float farPlane, float lambda, float (&splits)[CascadeCount]);
		// Görüş hacminin [nearDepth, farDepth] diliminin sınır küresi (dünya uzayı). Kamera dönünce yarıçap değişmez.
		struct Sphere {
			glm::vec3 center{ 0.0f };
			float radius = 0.0f;
		};
		static Sphere sliceBoundingSphere(const RenderView& view, float nearDepth, float farDepth);
		// Kürenin directional ışıktan ortografik izdüşümü; merkez texel adımlarına oturtulur. nearExtension: ışığa doğru
		// kürenin önündeki gölge atanlar için yakın düzlemin ek uzaklığı.
		static glm::mat4 cascadeMatrix(const Sphere& sphere, const glm::vec3& lightDirection, uint32_t resolution, float nearExtension = 0.0f);
		static glm::mat4 lightRotation(const glm::vec3& lightDirection);
		// Atlas: kareler (2'nin kuvveti) gruplar halinde (bir ışığın kareleri birlikte küçülür; küçük grup önemli). Sığmazsa
		// en önemsiz grupların kareleri yarıya iner (MinTileSize'a kadar), yine sığmazsa onlar düşer (size = 0). Atlasın
		// kenarını döner; positions: karelerin sol üst köşesi (texel).
		struct AtlasRequest {
			uint32_t size = 0;
			uint32_t group = 0;
		};
		static uint32_t packAtlas(std::span<AtlasRequest> requests, std::vector<glm::uvec2>& positions, uint32_t maxSize = MaxAtlasSize);
	private:
		struct Caster {
			const GpuMesh* mesh;
			const Submesh* submesh;
			const GpuMaterial* material;
			const glm::mat4* world;
			RHI::ResourceSetHandle skin;
			AABB bounds;
			uint8_t variant;	// bit 0 alpha mask, bit 1 çift taraflı, bit 2 skin'li
		};
		struct Map {
			glm::mat4 viewProjection{ 1.0f };
			uint32_t x = 0, y = 0, size = 0;	// atlasta (kaskatlarda kullanılmaz)
			uint32_t first = 0, count = 0;		// m_drawList'te
		};
		void cullInto(Map& map, const glm::mat4& viewProjection);
		void submit(RHI::CommandList& commandList, const Map& map);

		RHI::Device& m_device;
		AssetManager& m_assets;
		RHI::ShaderHandle m_shaders[4];		// [alpha mask | skin'li << 1]
		RHI::PipelineHandle m_pipelines[8];	// Caster::variant

		std::vector<Caster> m_casters;
		std::vector<uint32_t> m_drawList;
		Map m_cascades[CascadeCount];
		uint32_t m_cascadeResolution = 0;
		bool m_directional = false;
		std::vector<Map> m_tiles;
		uint32_t m_atlasSize = 0;
		uint32_t m_drawCalls = 0;
		std::vector<AtlasRequest> m_requests;
		std::vector<glm::uvec2> m_positions;
		std::vector<AABB> m_lightSpaceBounds;
	};
}
