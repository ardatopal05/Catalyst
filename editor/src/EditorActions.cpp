#include "EditorActions.h"
#include "Commands/SceneCommands.h"
#include "UI/EditorUI.h"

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
	}
	if (entity) {
		if (kind != CreateKind::Empty && kind != CreateKind::DirectionalLight && kind != CreateKind::PointLight && kind != CreateKind::SpotLight
			&& kind != CreateKind::Camera)
			entity.setName(createName(kind));
		context.execute(EntityPresenceCommand::created(std::string("Oluştur: ") + createName(kind), { entity }));
	}
	return entity;
}

void Actions::populateDefaultScene(Scene& scene) {
	const Entity camera = scene.createEntity("Ana Kamera");
	camera.addComponent<Camera>().primary = true;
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
