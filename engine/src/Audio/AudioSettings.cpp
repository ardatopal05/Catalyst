#include "Audio/AudioSettings.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace Catalyst;

namespace {
	AudioSettings& projectSettings() {
		static AudioSettings settings;
		return settings;
	}

	float sanitize(float volume) {
		return std::isfinite(volume) ? std::clamp(volume, 0.0f, 1.0f) : 1.0f;
	}
}

float AudioSettings::getVolume(AudioGroup group) const {
	switch (group) {
	case AudioGroup::Music: return musicVolume;
	case AudioGroup::Effects: return effectsVolume;
	default: return masterVolume;
	}
}

void AudioSettings::setVolume(AudioGroup group, float volume) {
	volume = sanitize(volume);
	switch (group) {
	case AudioGroup::Music: musicVolume = volume; break;
	case AudioGroup::Effects: effectsVolume = volume; break;
	default: masterVolume = volume; break;
	}
}

const AudioSettings& AudioSettings::getProject() {
	return projectSettings();
}

void AudioSettings::setProject(const AudioSettings& settings) {
	projectSettings() = settings;
}

std::string AudioSettings::serialize(const AudioSettings& settings) {
	YAML::Emitter out;
	out << YAML::Comment("Catalyst ses ayarları (Proje Ayarları > Ses)");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << 1;
	out << YAML::Key << "masterVolume" << YAML::Value << settings.masterVolume;
	out << YAML::Key << "musicVolume" << YAML::Value << settings.musicVolume;
	out << YAML::Key << "effectsVolume" << YAML::Value << settings.effectsVolume;
	out << YAML::EndMap;
	return out.c_str();
}

std::optional<AudioSettings> AudioSettings::deserialize(std::string_view text, std::string* error) {
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return std::nullopt;
	if (!root->IsMap()) {
		if (error)
			*error = "beklenen bir YAML map'i";
		return std::nullopt;
	}
	AudioSettings settings;
	Yaml::readKey(*root, "masterVolume", settings.masterVolume);
	Yaml::readKey(*root, "musicVolume", settings.musicVolume);
	Yaml::readKey(*root, "effectsVolume", settings.effectsVolume);
	settings.masterVolume = sanitize(settings.masterVolume);
	settings.musicVolume = sanitize(settings.musicVolume);
	settings.effectsVolume = sanitize(settings.effectsVolume);
	return settings;
}

bool AudioSettings::load(const std::filesystem::path& file, std::string* error) {
	std::error_code ec;
	if (!std::filesystem::exists(file, ec)) {
		setProject({});
		return true;
	}
	std::ifstream stream(file, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	std::string problem;
	const std::optional<AudioSettings> settings = deserialize(text, &problem);
	if (!settings) {
		CATALYST_CORE_ERROR("Ses ayarları okunamadı ({0}): {1}; varsayılanlar kullanılıyor.", PathText::toUtf8(file), problem);
		if (error)
			*error = problem;
		setProject({});
		return false;
	}
	setProject(*settings);
	return true;
}

bool AudioSettings::save(const std::filesystem::path& file, std::string* error) {
	std::error_code ec;
	std::filesystem::create_directories(file.parent_path(), ec);
	return Yaml::writeFile(file, serialize(getProject()), error);
}
