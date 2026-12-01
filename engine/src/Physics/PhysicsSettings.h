#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Physics.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Catalyst {
	// Projenin fizik ayarları (ProjectSettings/Physics.yaml; Proje Ayarları > Fizik). Her fizik dünyası kurulurken projenin
	// ayarlarını kopyalar (Play'e basınca geçerli olur).
	struct CATALYST_API PhysicsSettings {
		static constexpr const char* SettingsFile = "ProjectSettings/Physics.yaml";	// projenin köküne göre

		Vector3 gravity{ 0.0f, -9.81f, 0.0f };
		float fixedTimestep = 1.0f / 60.0f;	// fizik ve onFixedUpdate bu aralıkla
		int maxStepsPerFrame = 4;			// yavaş frame'lerde en çok bu kadar adım (fazlası atılır: oyun yavaşlar, donmaz)
		// Katman çarpışma matrisi: collisionMatrix[a] bit b = a ve b katmanları çarpışır (simetrik tutulur).
		std::array<uint32_t, LayerMask::Count> collisionMatrix;

		PhysicsSettings() { collisionMatrix.fill(0xFFFFFFFFu); }

		bool canCollide(int a, int b) const {
			return a >= 0 && b >= 0 && a < LayerMask::Count && b < LayerMask::Count && ((collisionMatrix[a] >> b) & 1u) != 0;
		}
		void setCollision(int a, int b, bool collide);
		bool operator==(const PhysicsSettings&) const = default;

		static const PhysicsSettings& getProject();
		static void setProject(const PhysicsSettings& settings);
		// Dosya yoksa varsayılanlar; okunamazsa hata log'u ve varsayılanlar.
		static bool load(const std::filesystem::path& file, std::string* error = nullptr);
		static bool save(const std::filesystem::path& file, std::string* error = nullptr);
		static std::string serialize(const PhysicsSettings& settings);
		static std::optional<PhysicsSettings> deserialize(std::string_view text, std::string* error = nullptr);
	};

	// Katman adları (ProjectSettings/Layers.yaml; Proje Ayarları > Katmanlar). 0 "Default" ve 1 "Ignore Raycast" sabittir;
	// diğerleri boşsa kullanılmıyor.
	class CATALYST_API Layers {
	public:
		static constexpr const char* SettingsFile = "ProjectSettings/Layers.yaml";
		using Names = std::array<std::string, LayerMask::Count>;

		static Names getDefaults();
		static const Names& get();
		static void set(const Names& names);
		static const std::string& getName(int layer);
		// Adı verilen katman (büyük/küçük harf duyarlı; yoksa -1).
		static int find(std::string_view name);
		static bool isBuiltin(int layer) { return layer == LayerMask::Default || layer == LayerMask::IgnoreRaycast; }

		static bool load(const std::filesystem::path& file, std::string* error = nullptr);
		static bool save(const std::filesystem::path& file, std::string* error = nullptr);
		static std::string serialize(const Names& names);
		static std::optional<Names> deserialize(std::string_view text, std::string* error = nullptr);
	};
}
