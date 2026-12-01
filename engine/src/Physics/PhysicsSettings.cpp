#include "Physics/PhysicsSettings.h"
#include "Core/Log/EngineLog.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace Catalyst;

namespace {
	PhysicsSettings& projectSettings() {
		static PhysicsSettings settings;
		return settings;
	}

	Layers::Names& layerNames() {
		static Layers::Names names = Layers::getDefaults();
		return names;
	}

	std::optional<std::string> readText(const std::filesystem::path& file) {
		std::error_code ec;
		if (!std::filesystem::exists(file, ec))
			return std::nullopt;
		std::ifstream stream(file, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
	}

	bool writeText(const std::filesystem::path& file, const std::string& text, std::string* error) {
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		return Yaml::writeFile(file, text, error);
	}
}

// --- PhysicsSettings ---

void PhysicsSettings::setCollision(int a, int b, bool collide) {
	if (a < 0 || b < 0 || a >= LayerMask::Count || b >= LayerMask::Count)
		return;
	const auto apply = [&](int row, int column) {
		if (collide)
			collisionMatrix[row] |= 1u << column;
		else
			collisionMatrix[row] &= ~(1u << column);
	};
	apply(a, b);
	apply(b, a);
}

const PhysicsSettings& PhysicsSettings::getProject() {
	return projectSettings();
}

void PhysicsSettings::setProject(const PhysicsSettings& settings) {
	projectSettings() = settings;
}

std::string PhysicsSettings::serialize(const PhysicsSettings& settings) {
	YAML::Emitter out;
	out << YAML::Comment("Catalyst fizik ayarları (Proje Ayarları > Fizik)");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << 1;
	out << YAML::Key << "gravity" << YAML::Value;
	Yaml::write(out, settings.gravity);
	out << YAML::Key << "fixedTimestep" << YAML::Value << settings.fixedTimestep;
	out << YAML::Key << "maxStepsPerFrame" << YAML::Value << settings.maxStepsPerFrame;
	// Matris: yalnızca çarpışmayan çiftler (çoğu proje boş liste).
	out << YAML::Key << "ignoredLayerPairs" << YAML::Value << YAML::BeginSeq;
	for (int a = 0; a < LayerMask::Count; ++a) {
		for (int b = a; b < LayerMask::Count; ++b) {
			if (!settings.canCollide(a, b))
				out << YAML::Flow << YAML::BeginSeq << a << b << YAML::EndSeq;
		}
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;
	return out.c_str();
}

std::optional<PhysicsSettings> PhysicsSettings::deserialize(std::string_view text, std::string* error) {
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return std::nullopt;
	if (!root->IsMap()) {
		if (error)
			*error = "beklenen bir YAML map'i";
		return std::nullopt;
	}
	PhysicsSettings settings;
	Yaml::readKey(*root, "gravity", settings.gravity);
	Yaml::readKey(*root, "fixedTimestep", settings.fixedTimestep);
	if (!std::isfinite(settings.fixedTimestep) || settings.fixedTimestep <= 0.0f)
		settings.fixedTimestep = 1.0f / 60.0f;
	settings.fixedTimestep = std::clamp(settings.fixedTimestep, 1.0f / 1000.0f, 0.1f);
	int64_t steps = settings.maxStepsPerFrame;
	Yaml::readKey(*root, "maxStepsPerFrame", steps);
	settings.maxStepsPerFrame = static_cast<int>(std::clamp<int64_t>(steps, 1, 16));
	if (const YAML::Node pairs = (*root)["ignoredLayerPairs"]; pairs && pairs.IsSequence()) {
		for (const YAML::Node& pair : pairs) {
			int64_t a = -1, b = -1;
			if (pair.IsSequence() && pair.size() == 2 && Yaml::read(pair[0], a) && Yaml::read(pair[1], b))
				settings.setCollision(static_cast<int>(a), static_cast<int>(b), false);
		}
	}
	return settings;
}

bool PhysicsSettings::load(const std::filesystem::path& file, std::string* error) {
	const std::optional<std::string> text = readText(file);
	if (!text) {
		setProject({});
		return true;
	}
	std::string problem;
	std::optional<PhysicsSettings> settings = deserialize(*text, &problem);
	if (!settings) {
		CATALYST_CORE_ERROR("Fizik ayarları okunamadı ({0}): {1}; varsayılanlar kullanılıyor.", file.string(), problem);
		if (error)
			*error = problem;
		setProject({});
		return false;
	}
	setProject(*settings);
	return true;
}

bool PhysicsSettings::save(const std::filesystem::path& file, std::string* error) {
	return writeText(file, serialize(getProject()), error);
}

// --- Layers ---

Layers::Names Layers::getDefaults() {
	Names names;
	names[LayerMask::Default] = "Default";
	names[LayerMask::IgnoreRaycast] = "Ignore Raycast";
	return names;
}

const Layers::Names& Layers::get() {
	return layerNames();
}

void Layers::set(const Names& names) {
	Names& target = layerNames();
	const Names defaults = getDefaults();
	for (int i = 0; i < LayerMask::Count; ++i)
		target[i] = isBuiltin(i) ? defaults[i] : names[i];
}

const std::string& Layers::getName(int layer) {
	static const std::string empty;
	return layer >= 0 && layer < LayerMask::Count ? layerNames()[layer] : empty;
}

int Layers::find(std::string_view name) {
	if (name.empty())
		return -1;
	const Names& names = layerNames();
	for (int i = 0; i < LayerMask::Count; ++i) {
		if (names[i] == name)
			return i;
	}
	return -1;
}

std::string Layers::serialize(const Names& names) {
	YAML::Emitter out;
	out << YAML::Comment("Catalyst katman adları (Proje Ayarları > Katmanlar). Oyun kodu: LayerMask::get(\"Player\")");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << 1;
	out << YAML::Key << "layers" << YAML::Value << YAML::BeginMap;
	for (int i = 0; i < LayerMask::Count; ++i) {
		if (!isBuiltin(i) && !names[i].empty())
			out << YAML::Key << i << YAML::Value << YAML::DoubleQuoted << names[i];
	}
	out << YAML::EndMap;
	out << YAML::EndMap;
	return out.c_str();
}

std::optional<Layers::Names> Layers::deserialize(std::string_view text, std::string* error) {
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return std::nullopt;
	Names names = getDefaults();
	const YAML::Node layers = root->IsMap() ? (*root)["layers"] : YAML::Node();
	if (layers && layers.IsMap()) {
		for (const auto& entry : layers) {
			int64_t index = -1;
			std::string name;
			if (!Yaml::read(entry.first, index) || !Yaml::read(entry.second, name))
				continue;
			if (index >= 0 && index < LayerMask::Count && !isBuiltin(static_cast<int>(index)))
				names[static_cast<size_t>(index)] = name;
		}
	}
	return names;
}

bool Layers::load(const std::filesystem::path& file, std::string* error) {
	const std::optional<std::string> text = readText(file);
	if (!text) {
		set(getDefaults());
		return true;
	}
	std::string problem;
	const std::optional<Names> names = deserialize(*text, &problem);
	if (!names) {
		CATALYST_CORE_ERROR("Katman ayarları okunamadı ({0}): {1}; varsayılanlar kullanılıyor.", file.string(), problem);
		if (error)
			*error = problem;
		set(getDefaults());
		return false;
	}
	set(*names);
	return true;
}

bool Layers::save(const std::filesystem::path& file, std::string* error) {
	return writeText(file, serialize(get()), error);
}

// --- LayerMask (kullanıcı API'si, Catalyst/Physics.h) ---

LayerMask LayerMask::fromNames(std::initializer_list<std::string_view> names) {
	uint32_t bits = 0;
	for (const std::string_view name : names) {
		const int layer = Layers::find(name);
		if (layer < 0) {
			CATALYST_CORE_WARN("LayerMask: '{0}' adında bir katman yok (Proje Ayarları > Katmanlar).", name);
			continue;
		}
		bits |= 1u << layer;
	}
	return LayerMask(bits);
}

int LayerMask::nameToLayer(std::string_view name) {
	return Layers::find(name);
}

std::string LayerMask::layerToName(int layer) {
	return Layers::getName(layer);
}
