#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/UUID.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Catalyst {
	struct SceneData;

	// Görüntünün ekran renklerine nasıl sığdırıldığı: parlak ışıklar beyaza yumuşakça yaklaşır.
	enum class ToneMapping : uint8_t {
		AgX,	// doğal: parlak renkler beyaza doğru solar, renk tonları kaymaz
		ACES,	// sinematik: daha kontrastlı ve doygun
		None,	// yok: 1'in üstü kesilir (parlak yerler düz beyaz)
	};

	enum class ExposureMode : uint8_t {
		Automatic,	// göz gibi: karanlıkta açılır, aydınlıkta kısılır
		Fixed,		// her zaman aynı (exposure ile)
	};

	// Sahnenin arka planı ve her yönden gelen ışığı.
	enum class SkyMode : uint8_t {
		Color,		// tek renk: arka plan kameranın rengi, ortam ışığı ambientColor
		Atmosphere,	// gerçekçi gökyüzü: rengi güneşin (sahnedeki ilk Directional ışık) yüksekliğine göre değişir
		Texture,	// HDR görüntü (360 derece panorama): arka plan ve ortam ışığı ondan
	};

	// Sahnenin ortamı ve görüntüsü (Işıklandırma paneli).
	struct Environment {
		// Gökyüzü. Atmosfer ve HDR görüntüde yüzeyler gökyüzünün ışığıyla aydınlanır ve onu yansıtır.
		SkyMode sky = SkyMode::Atmosphere;
		Texture skyTexture;			// Texture: panorama (.hdr; genişlik = 2 x yükseklik)
		float skyRotation = 0.0f;	// Texture: panoramanın dikey eksen etrafında dönüşü (derece)
		float skyIntensity = 1.0f;	// gökyüzünün ve ondan gelen ışığın parlaklığı (güneşin kendi ışığı değil)
		float atmosphereHaze = 1.0f;	// Atmosphere: pus (0 çok berrak, 1 açık bir gün, büyük = puslu)
		float sunSize = 1.0f;		// Atmosphere: güneş diskinin görünen çapı (derece; gerçekte 0.53)
		// Atmosphere: uzaktaki nesnelerin havanın rengine karışması (hava perspektifi). 1 gerçekteki kadar (ancak kilometrelerce
		// uzakta belirgin), büyük değerler daha yakından başlatır; 0 kapalı.
		float aerialPerspective = 1.0f;

		// Sis: uzaklaştıkça nesneler sise karışır. Yoğunluk sis yüksekliğinin altında sabit, üstünde yükseldikçe azalır.
		// Sis güneşin, lambaların ve gökyüzünün ışığını saçar; ışık huzmeleri açıkken gölgeler sisin içinde huzmeler oluşturur.
		bool fog = false;
		float fogDensity = 0.01f;		// sis yüksekliğinin altında: 0.01'de 100 metre ötesi üçte bir görünür (büyük = daha yoğun)
		float fogHeight = 0.0f;			// sis bu yüksekliğe kadar yoğun (metre)
		float fogFalloff = 20.0f;		// sis yüksekliğinin üstünde her bu kadar metrede yoğunluk üçte birine iner
		Color fogColor{ 1.0f, 1.0f, 1.0f };	// sisin ışığı saçtığı renk (beyaz: ışığın kendi rengi)
		float fogSunGlow = 0.6f;		// güneşe ve lambalara doğru bakınca sisin parlaması: 0 her yöne eşit, 0.95 çok güçlü
		bool fogLightShafts = true;		// ışık huzmeleri: gölgeler sisin içinde görünür, nokta ve spot ışıklar sisi aydınlatır

		// Ortam ışığı (Color): hiçbir ışığın doğrudan görmediği yüzeyler de bu kadar aydınlanır.
		Color ambientColor{ 0.42f, 0.46f, 0.52f };
		float ambientIntensity = 0.35f;

		// Pozlama (EV: +1 iki kat aydınlık, -1 yarı yarıya). Otomatikte görüntü ortalama bir parlaklığa çekilir, exposure
		// onun üstüne eklenir; sabitte görüntü 2^exposure ile çarpılır.
		ExposureMode exposureMode = ExposureMode::Automatic;
		float exposure = 0.0f;
		float autoExposureMin = -3.0f;	// otomatik pozlama en fazla bu kadar kısar (EV)
		float autoExposureMax = 2.0f;	// ve en fazla bu kadar açar (EV)
		float brightAdaptationSpeed = 3.0f;	// aydınlığa uyum hızı (saniyede; büyük = hızlı)
		float darkAdaptationSpeed = 1.0f;	// karanlığa uyum hızı (göz karanlığa daha yavaş alışır)
		ToneMapping toneMapping = ToneMapping::AgX;
	};

	// Entity'lerden oluşan bir dünya. Motor sahnedeki her şeyi kendisi günceller ve çizer: çizmek için bir entity'ye
	// MeshRenderer, aydınlatmak için Light, görmek için Camera eklemek yeterli.
	class CATALYST_API Scene {
	public:
		explicit Scene(std::string_view name = "Scene");
		~Scene();
		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;

		const std::string& getName() const;
		void setName(std::string_view name);

		// Yeni entity (Transform'u orijinde). parent verilirse onun çocuğu olarak.
		Entity createEntity(std::string_view name = "Entity");
		Entity createEntity(std::string_view name, Entity parent);
		// Hazır bir şekil: MeshRenderer'lı (varsayılan materyalli) yeni entity; küp, küre ve kapsül collider'larıyla.
		Entity createPrimitive(PrimitiveType type, Entity parent = {});
		// Entity'yi bütün çocuklarıyla siler. Oyun kodu çalışırken çağrılırsa frame'in sonunda silinir
		// (ertelenmiş silme); o ana kadar entity geçerli kalır.
		void destroy(Entity entity);
		// Entity'nin bütün bileşenleri ve çocuklarıyla bir kopyasını oluşturur.
		// Kopya, original ile aynı parent'ın altına konur.
		Entity instantiate(Entity original);
		// Prefab'ın bir örneğini oluşturur. Prefab'daki konumunda ya da verilen konum ve
		// dönüşle; parent verilirse onun çocuğu olarak (konum parent'a göre). Prefab bulunamazsa geçersiz entity.
		Entity instantiate(const Prefab& prefab, Entity parent = {});
		Entity instantiate(const Prefab& prefab, const Vector3& position, const Quaternion& rotation = Quaternion::identity, Entity parent = {});

		// İsmi verilen ilk entity (yoksa geçersiz entity).
		Entity findByName(std::string_view name) const;
		Entity findByID(UUID id) const;
		// T bileşenini (ya da Behaviour'unu) taşıyan bütün entity'ler.
		template<typename T>
		std::vector<Entity> findEntitiesWith() const;

		// Parent'ı olmayan entity'ler (hiyerarşinin kökleri), oluşturulma sırasıyla.
		std::vector<Entity> getRootEntities() const;
		size_t getEntityCount() const;

		Environment& getEnvironment();
		const Environment& getEnvironment() const;
	private:
		friend class Entity;
		friend class SceneHost;
		friend class Transform;

		std::vector<Entity> findEntitiesWithBuiltin(Detail::ComponentId id) const;
		std::vector<Entity> getEntitiesWithBehaviours() const;

		std::unique_ptr<SceneData> m_data;
	};

	template<typename T>
	std::vector<Entity> Scene::findEntitiesWith() const {
		if constexpr (std::is_base_of_v<Behaviour, T>) {
			std::vector<Entity> result;
			for (Entity entity : getEntitiesWithBehaviours()) {
				if (entity.getComponent<T>())
					result.push_back(entity);
			}
			return result;
		}
		else {
			return findEntitiesWithBuiltin(Detail::ComponentIdOf<T>::value);
		}
	}
}
