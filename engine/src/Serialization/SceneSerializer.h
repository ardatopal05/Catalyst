#pragma once
#include "Core/Base.h"
#include "Catalyst/Reflection.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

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

		CATALYST_API bool save(const Scene& scene, const std::filesystem::path& path, std::string* error = nullptr);
		CATALYST_API std::unique_ptr<Scene> load(const std::filesystem::path& path, std::string* error = nullptr);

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
