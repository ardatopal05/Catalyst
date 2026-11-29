#include "DemoScene.h"

#include "scripts/Bobber.h"
#include "scripts/LightPulse.h"
#include "scripts/Rotator.h"

#include <algorithm>

using namespace Catalyst;

namespace {
	Entity addShape(Scene& scene, std::string_view name, PrimitiveType type, const char* material, const Vector3& position, Entity parent = {}) {
		const Entity entity = scene.createPrimitive(type, parent);
		entity.setName(name);
		entity.getTransform().position = position;
		entity.getComponent<MeshRenderer>()->materials = { Material::load(material) };
		return entity;
	}
}

std::vector<Demo::ModelEntry> Demo::getAvailableModels(AssetManager& assets) {
	std::vector<ModelEntry> result;
	for (const ModelEntry& entry : Models) {
		if (assets.findByPath(entry.path).isValid())
			result.push_back(entry);
	}
	return result;
}

Entity Demo::addModel(Scene& scene, AssetManager& assets, const char* modelPath) {
	const UUID modelID = assets.findByPath(modelPath);
	const ModelAsset* model = modelID.isValid() ? assets.getModel(modelID) : nullptr;
	if (modelID.isValid() && !model) {
		assets.waitForLoads();	// boyutu (ölçek için) gerekli
		model = assets.getModel(modelID);
	}
	if (!model) {
		CATALYST_WARN("Model bulunamadı: {0}", modelPath);
		return {};
	}
	const Entity root = scene.createEntity("Model");
	root.addComponent<Rotator>().speed = 20.0f;
	// Lantern ~25 birim, DamagedHelmet ~2 birim: ~2 birim boyuna ölçeklenir, tabanının ortası orijine oturtulur.
	const AABB& bounds = model->bounds;
	const glm::vec3 size = bounds.max - bounds.min;
	root.getTransform().scale = Vector3(2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f }));
	const Entity pivot = instantiateModel(assets, scene, modelID, root);
	const glm::vec3 center = bounds.getCenter();
	pivot.getTransform().position = { -center.x, -bounds.min.y, -center.z };
	return root;
}

void Demo::buildScene(Scene& scene, AssetManager& assets, const char* modelPath) {
	const Entity camera = scene.createEntity("Ana Kamera");
	camera.addComponent<Camera>().primary = true;
	camera.getTransform().position = { 4.5f, 3.2f, 7.5f };
	camera.getTransform().lookAt({ 0.0f, 0.8f, -1.0f });

	const Entity sun = scene.createEntity("Güneş");
	Light& sunLight = sun.addComponent<Light>();
	sunLight.type = LightType::Directional;
	sunLight.color = { 1.0f, 0.97f, 0.92f };
	sunLight.intensity = 2.5f;
	sun.getTransform().position = { 0.0f, 4.0f, 0.0f };
	sun.getTransform().rotation = Quaternion::lookRotation({ -0.35f, -1.0f, -0.45f });

	// Zemin: 24 x 24 birim, damalı texture 12 kez tekrarlanır (Ground.cmat: Tiling).
	addShape(scene, "Zemin", PrimitiveType::Plane, "materials/Ground.cmat", Vector3::zero).getTransform().scale = Vector3(2.4f);
	addModel(scene, assets, modelPath);

	addShape(scene, "Kırmızı Küp", PrimitiveType::Cube, "materials/Red.cmat", { -2.6f, 0.5f, 0.4f });
	addShape(scene, "Mavi Küre", PrimitiveType::Sphere, "materials/Blue.cmat", { 2.5f, 0.6f, 0.6f }).addComponent<Bobber>();
	addShape(scene, "Yeşil Kapsül", PrimitiveType::Capsule, "materials/Green.cmat", { -1.4f, 0.7f, -2.2f }).getTransform().scale = Vector3(0.7f);
	// Eşit olmayan ölçek: normaller normal matrisiyle doğru dönüşmeli.
	const Entity squashed = addShape(scene, "Eksik Texture", PrimitiveType::Cube, "materials/Missing.cmat", { 1.6f, 0.4f, -2.4f });
	squashed.getTransform().rotation = Quaternion::angleAxis(30.0f, Vector3::up);
	squashed.getTransform().scale = { 1.6f, 0.8f, 0.8f };

	// Dönen platform: çocukları (ve onların çocukları) parent'la birlikte döner. Platformun kendisi ölçeksiz:
	// ölçek çocuklara da geçeceği için yassı taban ayrı bir çocuk.
	const Entity platform = scene.createEntity("Döner Platform");
	platform.getTransform().position = { -4.3f, 0.0f, -3.4f };
	platform.addComponent<Rotator>().speed = 45.0f;
	const Entity base = addShape(scene, "Taban", PrimitiveType::Cube, "materials/Gold.cmat", { 0.0f, 0.1f, 0.0f }, platform);
	base.getTransform().scale = { 3.2f, 0.2f, 3.2f };
	for (int i = 0; i < 4; ++i) {
		const float angle = 90.0f * static_cast<float>(i);
		const Vector3 offset = Quaternion::angleAxis(angle, Vector3::up) * Vector3(1.15f, 0.0f, 0.0f);
		const char* material = i % 2 == 0 ? "materials/Red.cmat" : "materials/Blue.cmat";
		addShape(scene, std::format("Sütun {}", i + 1), PrimitiveType::Capsule, material, offset + Vector3(0.0f, 0.9f, 0.0f), platform)
			.getTransform().scale = Vector3(0.7f);
	}
	// Torun: kendi Rotator'ı olan bir kol ve ucundaki küre; platformla birlikte ve kendi ekseni etrafında döner.
	const Entity arm = scene.createEntity("Kol", platform);
	arm.getTransform().position = { 0.0f, 2.1f, 0.0f };
	arm.addComponent<Rotator>().speed = -120.0f;
	addShape(scene, "Uydu", PrimitiveType::Sphere, "materials/Green.cmat", { 1.0f, 0.0f, 0.0f }, arm).getTransform().scale = Vector3(0.4f);

	// Nokta ve spot ışıklar
	const Entity warm = scene.createEntity("Sıcak Işık");
	warm.getTransform().position = { -1.2f, 1.4f, 1.2f };
	Light& warmLight = warm.addComponent<Light>();
	warmLight.color = Color::orange;
	warmLight.intensity = 3.0f;
	warmLight.range = 6.0f;
	warm.addComponent<LightPulse>();

	const Entity spot = scene.createEntity("Spot Işık");
	spot.getTransform().position = { 1.6f, 3.5f, -2.4f };
	spot.getTransform().lookAt({ 1.6f, 0.0f, -2.4f });
	Light& spotLight = spot.addComponent<Light>();
	spotLight.type = LightType::Spot;
	spotLight.color = Color(0.55f, 0.75f, 1.0f);
	spotLight.intensity = 4.0f;
	spotLight.range = 8.0f;
	spotLight.spotAngle = 45.0f;
}

void Demo::buildStressScene(Scene& scene, uint32_t size) {
	const Entity sun = scene.createEntity("Güneş");
	Light& light = sun.addComponent<Light>();
	light.type = LightType::Directional;
	light.intensity = 2.5f;
	sun.getTransform().rotation = Quaternion::lookRotation({ -0.35f, -1.0f, -0.45f });
	const Entity camera = scene.createEntity("Ana Kamera");
	camera.addComponent<Camera>();
	camera.getTransform().position = { 0.0f, 12.0f, 18.0f };
	camera.getTransform().lookAt(Vector3::zero);

	const Material materials[] = { Material::load("materials/Red.cmat"), Material::load("materials/Blue.cmat"), Material::load("materials/Green.cmat") };
	const Mesh cube = Mesh::primitive(PrimitiveType::Cube);
	const float spacing = 0.3f;
	for (uint32_t y = 0; y < size; ++y) {
		for (uint32_t x = 0; x < size; ++x) {
			const Entity entity = scene.createEntity("Küp");
			Transform& transform = entity.getTransform();
			transform.position = { (static_cast<float>(x) - static_cast<float>(size) * 0.5f) * spacing, 0.1f,
				(static_cast<float>(y) - static_cast<float>(size) * 0.5f) * spacing };
			transform.scale = Vector3(0.2f);
			MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
			renderer.mesh = cube;
			renderer.materials = { materials[(x + y) % 3] };
		}
	}
}
