#include "Asset/AssetTypes.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

using namespace Catalyst;

namespace {
	constexpr std::array<std::pair<AssetType, const char*>, 11> TypeNames = { {
		{ AssetType::None, "None" },
		{ AssetType::Texture, "Texture" },
		{ AssetType::Mesh, "Mesh" },
		{ AssetType::Material, "Material" },
		{ AssetType::Shader, "Shader" },
		{ AssetType::Model, "Model" },
		{ AssetType::Scene, "Scene" },
		{ AssetType::Prefab, "Prefab" },
		{ AssetType::AudioClip, "AudioClip" },
		{ AssetType::AnimationClip, "AnimationClip" },
		{ AssetType::Font, "Font" },
	} };
}

const char* Catalyst::assetTypeName(AssetType type) {
	for (const auto& [value, name] : TypeNames) {
		if (value == type)
			return name;
	}
	return "None";
}

AssetType Catalyst::assetTypeFromString(std::string_view text) {
	for (const auto& [value, name] : TypeNames) {
		if (text == name)
			return value;
	}
	return AssetType::None;
}

AssetType Catalyst::assetTypeFromExtension(std::string_view extension) {
	std::string lower(extension);
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	if (lower == ".png" || lower == ".jpg" || lower == ".jpeg" || lower == ".tga" || lower == ".bmp" || lower == ".hdr")
		return AssetType::Texture;
	if (lower == ".glb" || lower == ".gltf")
		return AssetType::Model;
	if (lower == ".cmat")
		return AssetType::Material;
	if (lower == ".hlsl")
		return AssetType::Shader;
	if (lower == ".cscene")
		return AssetType::Scene;
	if (lower == ".cprefab")
		return AssetType::Prefab;
	if (lower == ".wav" || lower == ".mp3" || lower == ".ogg" || lower == ".flac")
		return AssetType::AudioClip;
	if (lower == ".ttf" || lower == ".otf")
		return AssetType::Font;
	return AssetType::None;
}

UUID Catalyst::makeSubAssetID(UUID parent, AssetType type, uint32_t index) {
	// SplitMix64 karıştırması: aynı girdiler hep aynı, farklı girdiler pratikte asla çakışmayan kimlik.
	uint64_t x = parent.getValue() ^ (static_cast<uint64_t>(type) << 56) ^ (static_cast<uint64_t>(index) * 0x9E3779B97F4A7C15ull);
	x += 0x9E3779B97F4A7C15ull;
	x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
	x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
	x ^= x >> 31;
	return UUID(x != 0 ? x : 1);
}
