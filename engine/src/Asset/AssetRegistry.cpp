#include "Asset/AssetRegistry.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <system_error>

using namespace Catalyst;

namespace {
	std::string toLower(std::string_view text) {
		std::string result(text);
		std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return result;
	}

	bool isHiddenOrTemporary(const std::filesystem::path& path) {
		const std::string name = PathText::toUtf8(path.filename());
		return name.empty() || name.front() == '.' || name.front() == '~' || name.ends_with(".tmp") || name.ends_with("~");
	}

	// Normal map'ler linear okunmalı: dosya adı "normal" içeriyorsa varsayılan import ayarı sRGB değil.
	TextureImportSettings defaultTextureSettings(const std::filesystem::path& path) {
		TextureImportSettings settings;
		const std::string name = toLower(PathText::toUtf8(path.stem()));
		if (name.find("normal") != std::string::npos || name.ends_with("_n") || name.ends_with("_nrm"))
			settings.sRGB = false;
		return settings;
	}
}

std::string AssetRegistry::makeKey(std::string_view path) {
	std::string key = toLower(path);
	std::replace(key.begin(), key.end(), '\\', '/');
	return key;
}

std::filesystem::path AssetRegistry::getMetaPath(const std::filesystem::path& assetPath) {
	std::filesystem::path meta = assetPath;
	meta += MetaExtension;
	return meta;
}

std::string AssetRegistry::makeRelative(const std::filesystem::path& absolutePath) const {
	std::error_code ec;
	const std::filesystem::path relative = std::filesystem::relative(absolutePath, m_root, ec);
	if (ec || relative.empty() || relative.native().starts_with(L".."))
		return {};
	return PathText::toGenericUtf8(relative);
}

std::filesystem::path AssetRegistry::getAbsolutePath(const AssetMetadata& metadata) const {
	return metadata.path.empty() ? std::filesystem::path() : m_root / PathText::fromUtf8(metadata.path);
}

void AssetRegistry::indexPath(const AssetMetadata& metadata) {
	if (!metadata.path.empty() && metadata.parent == UUID::invalid())
		m_byPath[makeKey(metadata.path)] = metadata.id;
}

void AssetRegistry::scan(const std::filesystem::path& root) {
	CATALYST_PROFILE_FUNCTION();
	// Dosyalı girdiler temizlenir; hazır ve bellekteki asset'ler kalır.
	std::erase_if(m_assets, [](const auto& entry) { return entry.second.hasFile() || entry.second.parent != UUID::invalid(); });
	m_byPath.clear();
	m_root = root;

	std::error_code ec;
	if (!std::filesystem::is_directory(root, ec)) {
		CATALYST_CORE_WARN("Asset klasörü bulunamadı: {0}", PathText::toUtf8(root));
		return;
	}
	std::vector<std::filesystem::path> files;
	for (auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
		it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
		if (ec)
			break;
		if (isHiddenOrTemporary(it->path())) {
			if (it->is_directory(ec))
				it.disable_recursion_pending();
			continue;
		}
		if (it->is_regular_file(ec) && assetTypeFromExtension(PathText::toUtf8(it->path().extension())) != AssetType::None)
			files.push_back(it->path());
	}
	// Sıralı: aynı kimliği taşıyan iki dosyada hangisinin yeni kimlik alacağı her seferinde aynı olsun.
	std::sort(files.begin(), files.end());
	for (const std::filesystem::path& file : files)
		registerFile(file);
	CATALYST_CORE_INFO("Asset'ler tarandı: {0} dosya ({1})", files.size(), PathText::toUtf8(root));
}

AssetMetadata* AssetRegistry::registerFile(const std::filesystem::path& absolutePath) {
	const AssetType type = assetTypeFromExtension(PathText::toUtf8(absolutePath.extension()));
	const std::string relative = makeRelative(absolutePath);
	if (type == AssetType::None || relative.empty())
		return nullptr;

	AssetMetadata metadata;
	metadata.type = type;
	metadata.path = relative;
	metadata.name = PathText::toUtf8(absolutePath.filename());
	if (type == AssetType::Texture)
		metadata.texture = defaultTextureSettings(absolutePath);

	const std::filesystem::path metaPath = getMetaPath(absolutePath);
	bool writeNewMeta = !readMeta(metaPath, metadata);
	metadata.type = type;	// uzantı esastır
	metadata.path = relative;
	metadata.name = PathText::toUtf8(absolutePath.filename());
	if (!metadata.id.isValid())
		metadata.id = UUID();

	// Aynı kimlik başka bir yolda kayıtlı mı?
	if (auto existing = m_assets.find(metadata.id); existing != m_assets.end() && existing->second.path != relative) {
		AssetMetadata& other = existing->second;
		std::error_code ec;
		const bool otherExists = other.hasFile() && std::filesystem::exists(getAbsolutePath(other), ec);
		if (otherExists) {
			// İki dosya aynı .meta'yı taşıyor (kopyalanmış): yenisine yeni kimlik.
			CATALYST_CORE_WARN("'{0}' ile '{1}' aynı asset kimliğini taşıyor (kopyalanmış .meta); '{1}' için yeni kimlik üretildi.", other.path, relative);
			metadata.id = UUID();
			metadata.subAssets.clear();
			writeNewMeta = true;
		}
		else {
			// Taşınmış: eski yol kaydını kaldır, kimlik aynı kalır.
			CATALYST_CORE_INFO("Asset taşındı: {0} -> {1}", other.path, relative);
			m_byPath.erase(makeKey(other.path));
		}
	}

	if (writeNewMeta)
		writeMeta(metadata);
	AssetMetadata& stored = m_assets[metadata.id] = std::move(metadata);
	indexPath(stored);
	// Alt asset'ler (modelin mesh/materyal/texture'ları): kimlikleri .meta'da.
	for (const SubAssetInfo& sub : stored.subAssets) {
		AssetMetadata child;
		child.id = sub.id;
		child.type = sub.type;
		child.name = sub.name;
		child.path = stored.path;
		child.parent = stored.id;
		child.subIndex = sub.index;
		m_assets[child.id] = std::move(child);
	}
	return &stored;
}

const AssetMetadata* AssetRegistry::onFileAdded(const std::filesystem::path& absolutePath) {
	if (isHiddenOrTemporary(absolutePath))
		return nullptr;
	return registerFile(absolutePath);
}

void AssetRegistry::onFileRemoved(const std::filesystem::path& absolutePath) {
	const std::string relative = makeRelative(absolutePath);
	const auto it = m_byPath.find(makeKey(relative));
	if (it == m_byPath.end())
		return;
	if (auto asset = m_assets.find(it->second); asset != m_assets.end())
		asset->second.missing = true;
	m_byPath.erase(it);
}

const AssetMetadata* AssetRegistry::get(UUID id) const {
	const auto it = m_assets.find(id);
	return it != m_assets.end() ? &it->second : nullptr;
}

AssetMetadata* AssetRegistry::getMutable(UUID id) {
	const auto it = m_assets.find(id);
	return it != m_assets.end() ? &it->second : nullptr;
}

const AssetMetadata* AssetRegistry::findByPath(std::string_view path) const {
	const auto it = m_byPath.find(makeKey(path));
	return it != m_byPath.end() ? get(it->second) : nullptr;
}

std::vector<const AssetMetadata*> AssetRegistry::getAll() const {
	std::vector<const AssetMetadata*> result;
	result.reserve(m_assets.size());
	for (const auto& [id, metadata] : m_assets)
		result.push_back(&metadata);
	std::sort(result.begin(), result.end(), [](const AssetMetadata* a, const AssetMetadata* b) {
		return a->path != b->path ? a->path < b->path : a->subIndex < b->subIndex;
	});
	return result;
}

void AssetRegistry::add(AssetMetadata metadata) {
	const UUID id = metadata.id;
	AssetMetadata& stored = m_assets[id] = std::move(metadata);
	indexPath(stored);
}

void AssetRegistry::remove(UUID id) {
	const auto it = m_assets.find(id);
	if (it == m_assets.end())
		return;
	if (!it->second.path.empty() && it->second.parent == UUID::invalid())
		m_byPath.erase(makeKey(it->second.path));
	m_assets.erase(it);
}

// --- .meta dosyası ---
//
//   # Catalyst asset dosyası: kaynak dosyayla birlikte taşıyın ve git'e ekleyin.
//   formatVersion: 1
//   id: "9F3A4C2B11D07E55"
//   type: Texture
//   texture:
//     sRGB: true
//     generateMips: true
//   audio:                  (ses dosyalarında)
//     loadType: Auto
//   font:                   (yazı tiplerinde)
//     weight: 0
//   subAssets:
//     - { id: "...", type: Mesh, name: Lantern, index: 0 }

bool AssetRegistry::readMeta(const std::filesystem::path& metaPath, AssetMetadata& metadata) const {
	std::error_code ec;
	if (!std::filesystem::exists(metaPath, ec))
		return false;
	std::string error;
	const std::optional<YAML::Node> root = Yaml::loadFile(metaPath, &error);
	if (!root || !root->IsMap()) {
		CATALYST_CORE_ERROR("Bozuk .meta dosyası ({0}): {1}; yeni kimlik üretilecek.", PathText::toUtf8(metaPath), error);
		return false;
	}
	UUID id = UUID::invalid();
	if (!Yaml::readKey(*root, "id", id) || !id.isValid()) {
		CATALYST_CORE_ERROR(".meta dosyasında kimlik yok: {0}", PathText::toUtf8(metaPath));
		return false;
	}
	metadata.id = id;
	if (const YAML::Node texture = (*root)["texture"]; texture && texture.IsMap()) {
		Yaml::readKey(texture, "sRGB", metadata.texture.sRGB);
		Yaml::readKey(texture, "generateMips", metadata.texture.generateMips);
	}
	if (const YAML::Node audio = (*root)["audio"]; audio && audio.IsMap()) {
		std::string loadType;
		if (Yaml::readKey(audio, "loadType", loadType))
			metadata.audio.loadType = loadType == "Decompressed" ? AudioLoadType::Decompressed : loadType == "Compressed" ? AudioLoadType::Compressed
				: AudioLoadType::Auto;
	}
	if (const YAML::Node font = (*root)["font"]; font && font.IsMap()) {
		double weight = 0.0;
		if (Yaml::readKey(font, "weight", weight))
			metadata.font.weight = std::isfinite(weight) ? static_cast<float>(std::clamp(weight, 0.0, 1000.0)) : 0.0f;
	}
	if (const YAML::Node subAssets = (*root)["subAssets"]; subAssets && subAssets.IsSequence()) {
		for (const YAML::Node& node : subAssets) {
			SubAssetInfo sub;
			std::string type;
			int64_t index = 0;
			if (!Yaml::readKey(node, "id", sub.id) || !Yaml::readKey(node, "type", type))
				continue;
			sub.type = assetTypeFromString(type);
			Yaml::readKey(node, "name", sub.name);
			Yaml::readKey(node, "index", index);
			sub.index = static_cast<uint32_t>(index);
			metadata.subAssets.push_back(std::move(sub));
		}
	}
	return true;
}

bool AssetRegistry::writeMeta(const AssetMetadata& metadata) const {
	if (!metadata.hasFile() || metadata.parent != UUID::invalid())
		return false;
	YAML::Emitter out;
	out << YAML::Comment("Catalyst asset dosyası: kaynak dosyayla birlikte taşıyın ve git'e ekleyin.");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << MetaFormatVersion;
	out << YAML::Key << "id" << YAML::Value;
	Yaml::write(out, metadata.id);
	out << YAML::Key << "type" << YAML::Value << assetTypeName(metadata.type);
	if (metadata.type == AssetType::Texture) {
		out << YAML::Key << "texture" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "sRGB" << YAML::Value << metadata.texture.sRGB;
		out << YAML::Key << "generateMips" << YAML::Value << metadata.texture.generateMips;
		out << YAML::EndMap;
	}
	if (metadata.type == AssetType::AudioClip) {
		const AudioLoadType loadType = metadata.audio.loadType;
		out << YAML::Key << "audio" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "loadType" << YAML::Value
			<< (loadType == AudioLoadType::Decompressed ? "Decompressed" : loadType == AudioLoadType::Compressed ? "Compressed" : "Auto");
		out << YAML::EndMap;
	}
	if (metadata.type == AssetType::Font) {
		out << YAML::Key << "font" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "weight" << YAML::Value << metadata.font.weight;
		out << YAML::EndMap;
	}
	if (!metadata.subAssets.empty()) {
		out << YAML::Key << "subAssets" << YAML::Value << YAML::BeginSeq;
		for (const SubAssetInfo& sub : metadata.subAssets) {
			out << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "id" << YAML::Value;
			Yaml::write(out, sub.id);
			out << YAML::Key << "type" << YAML::Value << assetTypeName(sub.type);
			out << YAML::Key << "name" << YAML::Value << sub.name;
			out << YAML::Key << "index" << YAML::Value << sub.index;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
	}
	out << YAML::EndMap;
	std::string error;
	if (!Yaml::writeFile(getMetaPath(getAbsolutePath(metadata)), out.c_str(), &error)) {
		CATALYST_CORE_ERROR(".meta yazılamadı ({0}): {1}", metadata.path, error);
		return false;
	}
	return true;
}
