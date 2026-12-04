#pragma once
#include "Core/Base.h"
#include "Catalyst/Reflection.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace YAML {
	class Emitter;
	class Node;
}

namespace Catalyst {
	class Scene;

	// Sahne dosyası (.cscene, YAML; roadmap 6.2). İnsan okuyabilir, git diff'i anlamlı:
	//
	//   formatVersion: 1
	//   name: Demo
	//   environment: { ambientColor: [0.42, 0.46, 0.52, 1], ambientIntensity: 0.35 }
	//   entities:                          # hiyerarşi sırasıyla (parent'lar çocuklarından önce)
	//     - id: "9F3A4C2B11D07E55"
	//       name: Döner Platform
	//       tag: ""
	//       active: true
	//       parent: "..."                  # köklerde yok
	//       components:
	//         Transform: { position: [0, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1] }
	//         MeshRenderer: { mesh: "CA7A11570000B001", materials: ["..."], enabled: true }
	//       behaviours:
	//         - type: Rotator
	//           enabled: true
	//           fields: { speed: 45, axis: [0, 1, 0] }
	//
	// Alanlar reflection'dan gezilir: yeni bir bileşen ya da script için okuma/yazma kodu yazılmaz. Entity ve asset
	// referansları kimlikle yazılır. Bilinmeyen bir bileşen ya da script (ör. silinmiş/adı değişmiş) atılmaz: verisi saklanır
	// ve sahne kaydedilince olduğu gibi geri yazılır.
	namespace SceneSerializer {
		inline constexpr uint32_t FormatVersion = 1;

		CATALYST_API std::string serialize(const Scene& scene);
		// scene boş olmalı. Başarısızsa false ve error (sahne yarım kalmış olabilir).
		CATALYST_API bool deserialize(Scene& scene, std::string_view text, std::string* error = nullptr);

		// Seçili entity'ler alt ağaçlarıyla, sahneden bağımsız bir metin olarak (editör: kopyala/yapıştır, silmeyi geri alma;
		// ileride prefab). Köklerin parent'ı da yazılır (geri yüklerken eski yerine konabilsin).
		CATALYST_API std::string serializeEntities(const Scene& scene, std::span<const Entity> roots);
		struct EntityReadOptions {
			bool overrideParent = false;	// true: kökler parent'ın çocuğu olur (geçersizse sahnenin kökü); false: metindeki parent'ları
			Entity parent;
			bool newIds = true;				// yapıştırma: yeni kimlikler, aralarındaki referanslar kopyalara bağlanır; false: geri yükleme
		};
		// Metindeki entity'leri sahneye ekler; eklenen kökleri (sırasıyla) döner. Hata olursa boş liste.
		CATALYST_API std::vector<Entity> deserializeEntities(Scene& scene, std::string_view text, const EntityReadOptions& options,
			std::string* error = nullptr);

		CATALYST_API bool save(const Scene& scene, const std::filesystem::path& path, std::string* error = nullptr);
		CATALYST_API std::unique_ptr<Scene> load(const std::filesystem::path& path, std::string* error = nullptr);

		// Hot reload (roadmap 8.3): predicate'in seçtiği tiplerde Behaviour'u olan entity'lerin bütün Behaviour'ları sahne
		// dosyasındaki biçimleriyle "çözülmemiş" veriye çevrilir (sıra ve alanlar korunur) ve örnekler yok edilir. Oyun
		// modülü boşaltılmadan önce. Sahne çalışmıyor olmalı. Etkilenen entity sayısı döner.
		CATALYST_API size_t detachBehaviours(Scene& scene, const std::function<bool(const Catalyst::Detail::BehaviourType&)>& predicate);
		// Çözülmemiş Behaviour verisinden tipi artık kayıtlı olanları oluşturur, alanlarını okur (yeni alanlar varsayılan
		// değerini alır, silinmiş alanlar atlanır). Modül yüklendikten sonra; sahne dosyası modülden önce açıldıysa da.
		// Kaç Behaviour oluşturulduğu döner.
		CATALYST_API size_t resolveBehaviours(Scene& scene);
		// Sahnede hâlâ bağlanamamış script tiplerinin adları (tekrarsız, sırayla).
		CATALYST_API std::vector<std::string> getUnresolvedBehaviourTypes(const Scene& scene);
		// Oyun kodu (script'ler) henüz yüklenmedi ama yüklenecek (editör: ilk derleme sürüyor). Bu sırada açılan sahnelerde
		// script'lerin bulunamaması beklenir: her biri için uyarı yazılmaz (verileri korunur, modül yüklenince bağlanır).
		CATALYST_API void setScriptsPending(bool pending);

		// Bir bileşen ya da script tipinin şema sürümü arttığında eski dosyaları yükselten fonksiyon (roadmap 6.2): eski
		// sürümdeki YAML map'ini yerinde yeni biçime getirir (ör. alan adı değişikliği). Sürüm sürüm zincirlenir.
		using Migration = std::function<void(YAML::Node& data, uint32_t fromVersion)>;
		CATALYST_API void registerMigration(std::string_view typeName, Migration migration);
	}

	// Reflection'ı gezen genel yazıcı/okuyucu (sahne dosyası; ileride prefab, undo, hot reload).
	namespace ReflectionSerializer {
		CATALYST_API void write(YAML::Emitter& out, const Reflection::TypeInfo& type, const void* object);
		// Dosyada olmayan alanlar varsayılanında kalır; bilinmeyenler yok sayılır. Entity referansları scene'de aranır.
		CATALYST_API void read(const YAML::Node& node, const Reflection::TypeInfo& type, void* object, const Scene* scene);
	}
}
