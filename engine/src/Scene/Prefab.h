#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/UUID.h"

#include <yaml-cpp/yaml.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	class AssetManager;
	class Scene;

	// Bir prefab asset'inin (.cprefab) yüklenmiş hali. Dosya sahne biçimindedir (tek köklü entity listesi); burada içindeki
	// prefab örnekleri açılmış, tek düz liste halinde. Kimlikler prefab içi kimliklerdir. Behaviour nesnesi tutmaz (yalnızca
	// YAML): oyun modülü yeniden yüklense de geçerli kalır.
	struct CATALYST_API PrefabData {
		UUID asset = UUID::invalid();
		UUID root = UUID::invalid();	// kökün prefab içi kimliği
		std::string name;				// kökün adı
		YAML::Node entities;			// düz entity listesi (sahne dosyasındaki biçimde, hiyerarşi sırasıyla); değiştirilmez
		std::vector<UUID> ids;			// entity'lerin prefab içi kimlikleri (aynı sırayla)
		std::vector<UUID> dependencies;	// içindeki prefab örneklerinin asset'leri (değişince bu da yeniden yüklenir)

		// .cprefab metninden. İçindeki prefab örnekleri assets'ten açılır (bulunamayan yer tutucu olur).
		static std::shared_ptr<const PrefabData> parse(UUID asset, std::string_view text, AssetManager* assets, std::string* error = nullptr);
	};

	// Prefab örnekleri (Unity: PrefabUtility). Bir örnek, prefab'ın entity'lerinin sahnedeki kopyasıdır; sahne dosyasında
	// yalnızca prefab'ın kimliği ve prefab'dan farkları (override'lar) yazılır, böylece prefab değişince örnekler de değişir.
	//
	//   - Kimlikler: kök örneğin kendi kimliği; diğerleri prefab içi kimlikten türetilir (deriveId, ters çevrilebilir).
	//     Bir entity'den prefab oluşturulunca prefab içi kimlikler bu entity'lerin kimliklerinden geri hesaplanır: entity'ler
	//     örneğe dönüşürken kimlikleri (ve onlara verilen referanslar) değişmez.
	//   - Override: örneğin prefab'dan farklı olan her şey (ad, etiket, aktiflik, katman, bileşen alanları, eklenen/silinen
	//     bileşen ve script'ler, silinen alt nesneler). Kökün konumu ve dönüşü her zaman override'dır (Unity gibi).
	//     Override'lar o an hesaplanır (bir değişiklik listesi tutulmaz): prefab'daki değere geri dönen alan override olmaz.
	//   - Örneğe sonradan eklenen alt nesneler örneğin parçası değildir; sahnede ayrıca yazılır.
	namespace PrefabUtility {
		CATALYST_API UUID deriveId(UUID instance, UUID local);
		// deriveId'nin tersi: örneğin içindeki bir sahne kimliğinin prefab içi kimliği.
		CATALYST_API UUID localId(UUID instance, UUID sceneId);

		// Entity bir prefab örneğinin parçası mı / kökü mü; örneğin kökü ve prefab'ı (değilse geçersiz).
		CATALYST_API bool isPartOfInstance(Entity entity);
		CATALYST_API bool isInstanceRoot(Entity entity);
		CATALYST_API Entity getInstanceRoot(Entity entity);
		CATALYST_API UUID getPrefab(Entity entity);
		// Sahnedeki örneklerin kökleri (prefab verilirse yalnızca onunkiler).
		CATALYST_API std::vector<Entity> getInstanceRoots(Scene& scene, UUID prefab = UUID::invalid());

		// Bir entity'den (alt ağacıyla) prefab dosyası metni. Prefab içi kimlikler root'un kimliğine göre geri hesaplanır;
		// sonra link() ile aynı entity'ler kimlikleri değişmeden örneğe dönüşür. Alt ağaçtaki başka prefab örnekleri açılır.
		CATALYST_API std::string createPrefabText(Entity root);
		// root ve alt ağacını prefab'ın örneği yapar (createPrefabText'le yazılmış prefab).
		CATALYST_API void link(Entity root, UUID prefab, AssetManager& assets);
		// Örneğin bağlantısını kaldırır: entity'ler sıradan entity olur (Unity: Unpack).
		CATALYST_API void unpack(Entity root);

		// Yeni bir örnek (id verilmezse yeni kimlik). Prefab bulunamazsa geçersiz entity.
		CATALYST_API Entity instantiate(Scene& scene, UUID prefab, Entity parent = {}, UUID id = UUID());

		// Örneğin override'ları, sahne dosyasındaki biçimde (entities / removedEntities). Örnek değilse boş node.
		CATALYST_API YAML::Node getOverrides(Entity root);
		// Bir entity'nin override edilen şeyleri: "name", "tag", "active", "layer", "Bileşen.alan", "+Bileşen" (eklenen),
		// "-Bileşen" (silinen), "Script#sıra.alan" ... Örneğin parçası değilse boş.
		CATALYST_API std::vector<std::string> getOverriddenProperties(Entity entity);
		// Örneğin (kökün yeri dışında) bir override'ı var mı (Inspector: Uygula / Geri al).
		CATALYST_API bool hasOverrides(Entity root);
		// İkisi birden, tek hesapla (Inspector).
		struct OverrideSummary {
			std::vector<std::string> properties;	// entity'nin (getOverriddenProperties)
			bool instanceHasOverrides = false;		// örneğin (hasOverrides)
		};
		CATALYST_API OverrideSummary summarizeOverrides(Entity entity);

		// Örneği verilen prefab verisiyle eşitler, override'ları uygular (getOverrides biçiminde). Yeni entity'ler oluşur,
		// prefab'dan çıkanlar silinir (onlara eklenmiş alt nesneler örneğin köküne taşınır).
		CATALYST_API void sync(Entity root, std::shared_ptr<const PrefabData> data, const YAML::Node& overrides);
		// Override'ları atar (kökün konumu ve dönüşü kalır).
		CATALYST_API void revert(Entity root, AssetManager& assets);
		// Örneğin şimdiki hali prefab'ın yeni içeriği olarak (dosya metni). Kökün konumu ve dönüşü prefab'ınki kalır.
		CATALYST_API std::string createApplyText(Entity root);
		// Prefab'ı değişmiş (asset yeniden yüklenmiş) örnekleri yeniden eşitler; override'lar eski veriye göre korunur.
		// Kaç örnek güncellendi.
		CATALYST_API size_t propagate(Scene& scene, AssetManager& assets);

		// Motorun içi (sahne dosyası okuyucusu): örneğin istenen hali, düz entity listesi olarak: prefab'ın listesi, kimlikler
		// türetilmiş, override'lar uygulanmış, her entity'de "_prefab" işareti (asset, instance, source). Kökün parent'ı yok.
		YAML::Node expand(const PrefabData& data, UUID instance, const YAML::Node& overrides);
	}
}
