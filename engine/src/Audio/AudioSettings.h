#pragma once
#include "Core/Base.h"
#include "Catalyst/Audio.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Catalyst {
	// Projenin ses ayarları (ProjectSettings/Audio.yaml; Proje Ayarları > Ses): grupların başlangıç ses seviyeleri.
	// Uygulama açılırken ses motoruna uygulanır; editörde her Play bunlarla başlar (oyun Audio::setVolume ile değiştirir).
	struct CATALYST_API AudioSettings {
		static constexpr const char* SettingsFile = "ProjectSettings/Audio.yaml";	// projenin köküne göre

		float masterVolume = 1.0f;
		float musicVolume = 1.0f;
		float effectsVolume = 1.0f;

		float getVolume(AudioGroup group) const;
		void setVolume(AudioGroup group, float volume);
		bool operator==(const AudioSettings&) const = default;

		static const AudioSettings& getProject();
		static void setProject(const AudioSettings& settings);
		// Dosya yoksa varsayılanlar; okunamazsa hata log'u ve varsayılanlar.
		static bool load(const std::filesystem::path& file, std::string* error = nullptr);
		static bool save(const std::filesystem::path& file, std::string* error = nullptr);
		static std::string serialize(const AudioSettings& settings);
		static std::optional<AudioSettings> deserialize(std::string_view text, std::string* error = nullptr);
	};
}
