#include "Catalyst/Asset.h"
#include "Asset/AssetManager.h"
#include "Animation/AnimationClipData.h"
#include "Audio/AudioClipData.h"
#include "Core/Log/EngineLog.h"

using namespace Catalyst;

// Kullanıcının asset referanslarının (Catalyst/Asset.h) motor tarafı: hepsi Application'ın kurduğu AssetManager'a sorar.
// Yönetici yoksa (ör. testlerde kurulmamışsa) referanslar geçersiz sayılır, çağrılar sessizce varsayılan döner.

namespace {
	AssetManager* manager() {
		return AssetManager::getCurrent();
	}

	bool isOfType(UUID id, AssetType type) {
		const AssetManager* assets = manager();
		const AssetMetadata* metadata = assets && id.isValid() ? assets->getMetadata(id) : nullptr;
		return metadata && metadata->type == type && !metadata->missing;
	}

	std::string nameOf(UUID id) {
		const AssetManager* assets = manager();
		const AssetMetadata* metadata = assets && id.isValid() ? assets->getMetadata(id) : nullptr;
		return metadata ? metadata->name : std::string();
	}

	UUID findByPath(std::string_view path, AssetType type, const char* function) {
		AssetManager* assets = manager();
		if (!assets)
			return UUID::invalid();
		const UUID id = assets->findByPath(path);
		const AssetMetadata* metadata = id.isValid() ? assets->getMetadata(id) : nullptr;
		if (!metadata || metadata->type != type) {
			CATALYST_CORE_ERROR("{0}: '{1}' bulunamadı (yol asset klasörüne göre olmalı, ör. \"materials/Kirmizi.cmat\").", function, path);
			return UUID::invalid();
		}
		return id;
	}

	// Materyalin tanımını değiştirip GPU'yu günceller.
	template<typename Function>
	void editMaterial(UUID id, Function&& edit) {
		AssetManager* assets = manager();
		const MaterialDefinition* current = assets ? assets->getMaterialDefinition(id) : nullptr;
		if (!current)
			return;
		MaterialDefinition definition = *current;
		edit(definition);
		assets->setMaterialDefinition(id, definition);
	}

	Vector4 materialValue(UUID id, std::string_view name) {
		AssetManager* assets = manager();
		const MaterialDefinition* definition = assets ? assets->getMaterialDefinition(id) : nullptr;
		if (!definition)
			return {};
		if (const auto it = definition->parameters.find(name); it != definition->parameters.end())
			return it->second;
		if (const MaterialLayout* layout = assets->getMaterialLayout(id)) {
			if (const MaterialParameterInfo* parameter = layout->findParameter(name))
				return parameter->defaultValue;
		}
		return {};
	}
}

// --- Texture ---

bool Texture::isValid() const { return isOfType(m_id, AssetType::Texture); }
std::string Texture::getName() const { return nameOf(m_id); }

uint32_t Texture::getWidth() const {
	const TextureAsset* texture = manager() && m_id.isValid() ? manager()->getTexture(m_id) : nullptr;
	return texture ? texture->width : 0;
}

uint32_t Texture::getHeight() const {
	const TextureAsset* texture = manager() && m_id.isValid() ? manager()->getTexture(m_id) : nullptr;
	return texture ? texture->height : 0;
}

Texture Texture::load(std::string_view path) { return Texture(findByPath(path, AssetType::Texture, "Texture::load")); }
Texture Texture::white() { return Texture(BuiltinAssets::WhiteTexture); }
Texture Texture::black() { return Texture(BuiltinAssets::BlackTexture); }

// --- AnimationClip ---

bool AnimationClip::isValid() const { return isOfType(m_id, AssetType::AnimationClip); }
std::string AnimationClip::getName() const { return nameOf(m_id); }

float AnimationClip::getLength() const {
	AssetManager* assets = manager();
	const std::shared_ptr<const AnimationClipData> data = assets && m_id.isValid() ? assets->getAnimationClip(m_id) : nullptr;
	return data ? data->length : 0.0f;
}

// --- AudioClip ---

bool AudioClip::isValid() const { return isOfType(m_id, AssetType::AudioClip); }
std::string AudioClip::getName() const { return nameOf(m_id); }
AudioClip AudioClip::load(std::string_view path) { return AudioClip(findByPath(path, AssetType::AudioClip, "AudioClip::load")); }

float AudioClip::getLength() const {
	AssetManager* assets = manager();
	const std::shared_ptr<const AudioClipData> data = assets && m_id.isValid() ? assets->getAudioClip(m_id) : nullptr;
	return data ? data->getLength() : 0.0f;
}

// --- Font ---

bool Font::isValid() const { return isOfType(m_id, AssetType::Font); }
std::string Font::getName() const { return nameOf(m_id); }
Font Font::load(std::string_view path) { return Font(findByPath(path, AssetType::Font, "Font::load")); }
Font Font::defaultFont() { return Font(BuiltinAssets::DefaultFont); }

// --- Prefab ---

bool Prefab::isValid() const { return isOfType(m_id, AssetType::Prefab); }
std::string Prefab::getName() const { return nameOf(m_id); }
Prefab Prefab::load(std::string_view path) { return Prefab(findByPath(path, AssetType::Prefab, "Prefab::load")); }

// --- Mesh ---

bool Mesh::isValid() const { return isOfType(m_id, AssetType::Mesh); }
std::string Mesh::getName() const { return nameOf(m_id); }

Mesh Mesh::primitive(PrimitiveType type) {
	switch (type) {
	case PrimitiveType::Cube: return Mesh(BuiltinAssets::CubeMesh);
	case PrimitiveType::Sphere: return Mesh(BuiltinAssets::SphereMesh);
	case PrimitiveType::Capsule: return Mesh(BuiltinAssets::CapsuleMesh);
	case PrimitiveType::Plane: return Mesh(BuiltinAssets::PlaneMesh);
	case PrimitiveType::Quad: return Mesh(BuiltinAssets::QuadMesh);
	}
	return Mesh(BuiltinAssets::CubeMesh);
}

// --- Material ---

bool Material::isValid() const { return isOfType(m_id, AssetType::Material); }
std::string Material::getName() const { return nameOf(m_id); }

Color Material::getColor() const { return getColor("BaseColor"); }
void Material::setColor(const Color& color) const { setColor("BaseColor", color); }

Color Material::getColor(std::string_view name) const {
	const Vector4 value = materialValue(m_id, name);
	return { value.x, value.y, value.z, value.w };
}

void Material::setColor(std::string_view name, const Color& color) const {
	editMaterial(m_id, [&](MaterialDefinition& definition) { definition.parameters[std::string(name)] = Vector4(color.r, color.g, color.b, color.a); });
}

float Material::getFloat(std::string_view name) const {
	return materialValue(m_id, name).x;
}

void Material::setFloat(std::string_view name, float value) const {
	editMaterial(m_id, [&](MaterialDefinition& definition) {
		Vector4& stored = definition.parameters[std::string(name)];
		stored.x = value;
	});
}

Texture Material::getTexture(std::string_view name) const {
	AssetManager* assets = manager();
	const MaterialDefinition* definition = assets ? assets->getMaterialDefinition(m_id) : nullptr;
	if (!definition)
		return {};
	const auto it = definition->textures.find(name);
	return it != definition->textures.end() ? Texture(it->second) : Texture();
}

void Material::setTexture(std::string_view name, const Texture& texture) const {
	editMaterial(m_id, [&](MaterialDefinition& definition) {
		if (texture.getID().isValid())
			definition.textures[std::string(name)] = texture.getID();
		else
			definition.textures.erase(std::string(name));
	});
}

bool Material::hasParameter(std::string_view name) const {
	AssetManager* assets = manager();
	const MaterialLayout* layout = assets ? assets->getMaterialLayout(m_id) : nullptr;
	return layout && (layout->findParameter(name) || layout->findTexture(name));
}

Material Material::clone() const {
	AssetManager* assets = manager();
	const MaterialDefinition* definition = assets ? assets->getMaterialDefinition(m_id) : nullptr;
	if (!definition)
		return {};
	return Material(assets->createMaterial(*definition, getName() + " (kopya)"));
}

Material Material::load(std::string_view path) { return Material(findByPath(path, AssetType::Material, "Material::load")); }
Material Material::defaultMaterial() { return Material(BuiltinAssets::DefaultMaterial); }
