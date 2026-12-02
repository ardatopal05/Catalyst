#include "EditorActions.h"
#include "Asset/EditorAssetManager.h"
#include "Commands/SceneCommands.h"
#include "Scene/Prefab.h"
#include "Serialization/Yaml.h"
#include "UI/EditorUI.h"

#include <fstream>

#include <imgui/imgui.h>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	const char* createName(Actions::CreateKind kind) {
		switch (kind) {
		case Actions::CreateKind::Empty: return "Boş Entity";
		case Actions::CreateKind::Cube: return "Küp";
		case Actions::CreateKind::Sphere: return "Küre";
		case Actions::CreateKind::Capsule: return "Kapsül";
		case Actions::CreateKind::Plane: return "Düzlem";
		case Actions::CreateKind::Quad: return "Quad";
		case Actions::CreateKind::DirectionalLight: return "Directional Light";
		case Actions::CreateKind::PointLight: return "Point Light";
		case Actions::CreateKind::SpotLight: return "Spot Light";
		case Actions::CreateKind::Camera: return "Kamera";
		case Actions::CreateKind::AudioSource: return "Ses Kaynağı";
		}
		return "Entity";
	}

	// Kopyalanacak/silinecek kökler: seçili olup üst entity'si seçili olmayanlar (hiyerarşi sırasıyla).
	std::vector<Entity> selectedRoots(EditorContext& context) {
		const std::vector<Entity> selected = context.getSelectedEntities();
		std::vector<Entity> roots;
		for (const Entity entity : selected) {
			bool underSelected = false;
			for (Entity parent = entity.getParent(); parent && !underSelected; parent = parent.getParent())
				underSelected = std::find(selected.begin(), selected.end(), parent) != selected.end();
			if (!underSelected)
				roots.push_back(entity);
		}
		return roots;
	}
}

Entity Actions::createEntity(EditorContext& context, CreateKind kind, Entity parent) {
	if (!context.isEditing())
		return {};
	Scene& scene = *context.editScene;
	if (parent && parent.getScene() != &scene)
		parent = {};
	// Prefab düzenlerken yeni nesneler prefab'ın kökünün altına (prefab'ın tek kökü olur).
	if (!parent && context.editingPrefab.isValid()) {
		const std::vector<Entity> roots = scene.getRootEntities();
		if (!roots.empty())
			parent = roots.front();
	}
	Entity entity;
	switch (kind) {
	case CreateKind::Empty: entity = scene.createEntity(createName(kind), parent); break;
	case CreateKind::Cube: entity = scene.createPrimitive(PrimitiveType::Cube, parent); break;
	case CreateKind::Sphere: entity = scene.createPrimitive(PrimitiveType::Sphere, parent); break;
	case CreateKind::Capsule: entity = scene.createPrimitive(PrimitiveType::Capsule, parent); break;
	case CreateKind::Plane: entity = scene.createPrimitive(PrimitiveType::Plane, parent); break;
	case CreateKind::Quad: entity = scene.createPrimitive(PrimitiveType::Quad, parent); break;
	case CreateKind::DirectionalLight:
	case CreateKind::PointLight:
	case CreateKind::SpotLight: {
		entity = scene.createEntity(createName(kind), parent);
		Light& light = entity.addComponent<Light>();
		light.type = kind == CreateKind::DirectionalLight ? LightType::Directional : kind == CreateKind::PointLight ? LightType::Point : LightType::Spot;
		if (kind == CreateKind::DirectionalLight)
			entity.getTransform().rotation = Quaternion::euler(-50.0f, -30.0f, 0.0f);	// Unity'deki varsayılan güneş açısı
		else
			entity.getTransform().position = { 0.0f, 2.0f, 0.0f };
		if (kind == CreateKind::SpotLight)
			entity.getTransform().rotation = Quaternion::euler(-90.0f, 0.0f, 0.0f);	// aşağı bakar
		break;
	}
	case CreateKind::Camera:
		entity = scene.createEntity(createName(kind), parent);
		entity.addComponent<Camera>();
		entity.getTransform().position = { 0.0f, 1.0f, 10.0f };
		break;
	case CreateKind::AudioSource:
		entity = scene.createEntity(createName(kind), parent);
		entity.addComponent<AudioSource>();
		break;
	}
	if (entity) {
		if (kind != CreateKind::Empty && kind != CreateKind::DirectionalLight && kind != CreateKind::PointLight && kind != CreateKind::SpotLight
			&& kind != CreateKind::Camera && kind != CreateKind::AudioSource)
			entity.setName(createName(kind));
		context.execute(EntityPresenceCommand::created(std::string("Oluştur: ") + createName(kind), { entity }));
	}
	return entity;
}

Entity Actions::createAudioSource(EditorContext& context, UUID clip, Entity parent) {
	const AssetMetadata* metadata = context.assets ? context.assets->getMetadata(clip) : nullptr;
	if (!context.isEditing() || !metadata || metadata->type != AssetType::AudioClip)
		return {};
	std::string name = metadata->name;
	if (const size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0)
		name.resize(dot);
	const Entity entity = context.editScene->createEntity(name, parent);
	entity.addComponent<AudioSource>().clip = AudioClip(clip);
	context.execute(EntityPresenceCommand::created("Ses ekle: " + name, { entity }));
	return entity;
}

void Actions::populateDefaultScene(Scene& scene) {
	const Entity camera = scene.createEntity("Ana Kamera");
	camera.addComponent<Camera>().primary = true;
	camera.addComponent<AudioListener>();
	camera.getTransform().position = { 0.0f, 1.5f, 8.0f };
	camera.getTransform().rotation = Quaternion::euler(-8.0f, 0.0f, 0.0f);
	const Entity sun = scene.createEntity("Güneş");
	Light& light = sun.addComponent<Light>();
	light.type = LightType::Directional;
	light.intensity = 2.0f;
	sun.getTransform().rotation = Quaternion::euler(-50.0f, -30.0f, 0.0f);
}

void Actions::drawCreateMenuItems(EditorContext& context, Entity parent) {
	const bool enabled = context.isEditing();
	if (ImGui::MenuItem(ICON_FA_CIRCLE_PLUS "  Boş Entity", nullptr, false, enabled))
		createEntity(context, CreateKind::Empty, parent);
	if (ImGui::BeginMenu(ICON_FA_CUBE "  3D Nesne", enabled)) {
		if (ImGui::MenuItem("Küp")) createEntity(context, CreateKind::Cube, parent);
		if (ImGui::MenuItem("Küre")) createEntity(context, CreateKind::Sphere, parent);
		if (ImGui::MenuItem("Kapsül")) createEntity(context, CreateKind::Capsule, parent);
		if (ImGui::MenuItem("Düzlem")) createEntity(context, CreateKind::Plane, parent);
		if (ImGui::MenuItem("Quad")) createEntity(context, CreateKind::Quad, parent);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(ICON_FA_LIGHTBULB "  Işık", enabled)) {
		if (ImGui::MenuItem("Directional Light")) createEntity(context, CreateKind::DirectionalLight, parent);
		if (ImGui::MenuItem("Point Light")) createEntity(context, CreateKind::PointLight, parent);
		if (ImGui::MenuItem("Spot Light")) createEntity(context, CreateKind::SpotLight, parent);
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem(ICON_FA_VIDEO "  Kamera", nullptr, false, enabled))
		createEntity(context, CreateKind::Camera, parent);
	if (ImGui::MenuItem(ICON_FA_VOLUME_HIGH "  Ses Kaynağı", nullptr, false, enabled))
		createEntity(context, CreateKind::AudioSource, parent);
}

void Actions::deleteSelection(EditorContext& context) {
	if (!context.isEditing())
		return;
	const std::vector<Entity> roots = selectedRoots(context);
	if (roots.empty())
		return;
	context.execute(EntityPresenceCommand::deleted(roots.size() == 1 ? "Sil: " + roots.front().getName() : "Sil", roots));
}

void Actions::duplicateSelection(EditorContext& context) {
	if (!context.isEditing())
		return;
	Scene& scene = *context.editScene;
	std::vector<Entity> copies;
	for (const Entity original : selectedRoots(context)) {
		// Kopya aslının hemen altına konur (aynı parent), Unity'deki gibi.
		const std::string text = SceneSerializer::serializeEntities(scene, std::vector<Entity>{ original });
		SceneSerializer::EntityReadOptions options;
		options.newIds = true;
		const std::vector<Entity> created = SceneSerializer::deserializeEntities(scene, text, options);
		if (created.empty())
			continue;
		SceneHost::setSiblingIndex(created.front(), SceneHost::getSiblingIndex(original) + 1);
		copies.push_back(created.front());
	}
	if (!copies.empty())
		context.execute(EntityPresenceCommand::created("Çoğalt", copies));
}

void Actions::copySelection(EditorContext& context) {
	const std::vector<Entity> roots = selectedRoots(context);
	if (!roots.empty())
		context.clipboard = SceneSerializer::serializeEntities(context.getActiveScene(), roots);
}

bool Actions::canPaste(const EditorContext& context) {
	return context.isEditing() && !context.clipboard.empty();
}

void Actions::paste(EditorContext& context) {
	if (!canPaste(context))
		return;
	Scene& scene = *context.editScene;
	// Seçili entity'nin kardeşi olarak (seçim yoksa köke).
	SceneSerializer::EntityReadOptions options;
	options.newIds = true;
	options.overrideParent = true;
	if (const Entity selected = scene.findByID(context.selection.getPrimary()))
		options.parent = selected.getParent();
	const std::vector<Entity> created = SceneSerializer::deserializeEntities(scene, context.clipboard, options);
	if (!created.empty())
		context.execute(EntityPresenceCommand::created("Yapıştır", created));
}

// --- Prefab'lar ---

namespace {
	EditorAssetManager* editorAssets(EditorContext& context) {
		return dynamic_cast<EditorAssetManager*>(context.assets);
	}

	// Dosya adı olamayacak karakterler atılır.
	std::string prefabFileName(std::string name) {
		std::string result;
		for (const char c : name) {
			if (std::string_view("<>:\"/\\|?*").find(c) == std::string_view::npos && static_cast<unsigned char>(c) >= 32)
				result.push_back(c);
		}
		while (!result.empty() && (result.back() == ' ' || result.back() == '.'))
			result.pop_back();
		return result.empty() ? std::string("Prefab") : result;
	}
}

bool Actions::writePrefabFile(EditorContext& context, UUID prefab, const std::string& text) {
	EditorAssetManager* assets = editorAssets(context);
	const AssetMetadata* metadata = assets ? assets->getMetadata(prefab) : nullptr;
	if (!metadata || !metadata->hasFile())
		return false;
	const std::filesystem::path path = assets->getRegistry().getAbsolutePath(*metadata);
	std::string error;
	if (!Yaml::writeFile(path, text, &error)) {
		CATALYST_ERROR("Prefab kaydedilemedi ({0}): {1}", metadata->path, error);
		return false;
	}
	// Dosya izleyicisini beklemeden: örnekler hemen güncellensin.
	const FileChange change{ FileChange::Action::Modified, path, {} };
	assets->onFilesChanged(std::span(&change, 1));
	return true;
}

UUID Actions::createPrefab(EditorContext& context, Entity entity, const std::filesystem::path& folder) {
	EditorAssetManager* assets = editorAssets(context);
	if (!context.isEditing() || !entity || !assets)
		return UUID::invalid();
	std::filesystem::path directory = folder;
	if (directory.empty())
		directory = context.assetFolder.empty() ? context.project.getAssetsDirectory() : context.assetFolder;
	const std::string stem = prefabFileName(entity.getName());
	std::filesystem::path path = directory / std::filesystem::path(std::u8string(stem.begin(), stem.end()) + u8".cprefab");
	std::error_code ec;
	for (int i = 2; std::filesystem::exists(path, ec) && i < 1000; ++i) {
		const std::string numbered = stem + " " + std::to_string(i);
		path = directory / std::filesystem::path(std::u8string(numbered.begin(), numbered.end()) + u8".cprefab");
	}
	std::filesystem::create_directories(directory, ec);
	{
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << PrefabUtility::createPrefabText(entity);
		if (!file) {
			CATALYST_ERROR("Prefab yazılamadı: {0}", path.string());
			return UUID::invalid();
		}
	}
	const AssetMetadata* metadata = assets->getRegistry().onFileAdded(path);
	if (!metadata)
		return UUID::invalid();
	const UUID prefab = metadata->id;
	const std::string assetPath = metadata->path;
	// Entity'ler kimlikleri değişmeden prefab'ın örneği olur (undo: bağlantı kalkar; dosya kalır).
	const std::vector<PrefabLinkCommand::Link> before = PrefabLinkCommand::capture(entity);
	PrefabUtility::link(entity, prefab, *assets);
	context.execute(std::make_unique<PrefabLinkCommand>("Prefab oluştur", before, PrefabLinkCommand::capture(entity)));
	CATALYST_INFO("Prefab oluşturuldu: {0}", assetPath);
	return prefab;
}

Entity Actions::instantiatePrefab(EditorContext& context, UUID prefab, Entity parent, const Vector3* position) {
	if (!context.isEditing())
		return {};
	if (prefab == context.editingPrefab) {
		CATALYST_WARN("Bir prefab kendi içine eklenemez.");
		return {};
	}
	Scene& scene = *context.editScene;
	if (!parent && context.editingPrefab.isValid()) {
		const std::vector<Entity> roots = scene.getRootEntities();
		if (!roots.empty())
			parent = roots.front();
	}
	const Entity root = PrefabUtility::instantiate(scene, prefab, parent);
	if (!root) {
		CATALYST_ERROR("Prefab eklenemedi (okunamadı ya da bulunamadı).");
		return {};
	}
	if (position)
		root.getTransform().setWorldPosition(*position);
	context.execute(EntityPresenceCommand::created("Prefab ekle: " + root.getName(), { root }));
	return root;
}

void Actions::applyPrefab(EditorContext& context, Entity entity) {
	const Entity root = PrefabUtility::getInstanceRoot(entity);
	if (!context.isEditing() || !root || !context.assets)
		return;
	const UUID prefab = PrefabUtility::getPrefab(root);
	const std::string text = PrefabUtility::createApplyText(root);
	if (text.empty() || !writePrefabFile(context, prefab, text))
		return;
	const size_t updated = PrefabUtility::propagate(*context.editScene, *context.assets);
	CATALYST_INFO("Prefab güncellendi: {0} ({1} örnek)", root.getName(), updated);
}

void Actions::revertPrefab(EditorContext& context, Entity entity) {
	const Entity root = PrefabUtility::getInstanceRoot(entity);
	if (!context.isEditing() || !root || !context.assets)
		return;
	const std::vector<Entity> roots{ root };
	const std::string before = SceneSerializer::serializeEntities(*context.editScene, roots);
	PrefabUtility::revert(root, *context.assets);
	const std::string after = SceneSerializer::serializeEntities(*context.editScene, roots);
	context.execute(std::make_unique<SubtreeReplaceCommand>("Prefab'a geri dön", root.getID(), before, after));
}

void Actions::unpackPrefab(EditorContext& context, Entity entity) {
	const Entity root = PrefabUtility::getInstanceRoot(entity);
	if (!context.isEditing() || !root)
		return;
	const std::vector<PrefabLinkCommand::Link> before = PrefabLinkCommand::capture(root);
	PrefabUtility::unpack(root);
	context.execute(std::make_unique<PrefabLinkCommand>("Prefab bağlantısını kopar", before, PrefabLinkCommand::capture(root)));
}
