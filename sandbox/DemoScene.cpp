#include "DemoScene.h"

#include "scripts/Bobber.h"
#include "scripts/LightPulse.h"
#include "scripts/Rotator.h"

#include <algorithm>

using namespace Catalyst;

// --- Kaynaklar ---

void DemoAssets::create(RHI::Device& device, const SceneRenderer& renderer) {
	m_defaults = renderer.getMaterialDefaults();
	plane = Mesh::create(device, Primitives::plane(24.0f, 1, 12.0f), "Plane");
	cube = Mesh::create(device, Primitives::cube(), "Cube");
	sphere = Mesh::create(device, Primitives::sphere(), "Sphere");
	capsule = Mesh::create(device, Primitives::capsule(0.35f, 1.4f), "Capsule");
	m_groundTexture = TextureLoader::create(device, Image::createCheckerboard(256, 2, { 190, 190, 190, 255 }, { 140, 140, 140, 255 }),
		ColorSpace::SRGB, "GroundChecker");

	ground.create(device, m_defaults, { .specular = 0.08f, .shininess = 16.0f, .albedoMap = m_groundTexture }, "Ground");
	red.create(device, m_defaults, { .baseColor = { 0.75f, 0.12f, 0.08f, 1.0f }, .specular = 0.4f, .shininess = 24.0f }, "Red");
	blue.create(device, m_defaults, { .baseColor = { 0.08f, 0.25f, 0.8f, 1.0f }, .specular = 0.9f, .shininess = 96.0f }, "Blue");
	green.create(device, m_defaults, { .baseColor = { 0.15f, 0.6f, 0.2f, 1.0f }, .specular = 0.3f, .shininess = 32.0f }, "Green");
	gold.create(device, m_defaults, { .baseColor = { 0.9f, 0.62f, 0.2f, 1.0f }, .specular = 0.8f, .shininess = 64.0f }, "Gold");
	// Bulunamayan texture yerine kullanılan magenta/siyah damalı texture'ın görünür örneği.
	missing.create(device, m_defaults, { .specular = 0.2f, .albedoMap = renderer.getMissingTexture() }, "Missing");

	// DamagedHelmet (lisansı yüzünden depoda değil) varsa o da listelenir ve o yüklenir (roadmap 3 bitti kriterinin modeli).
	for (const ModelEntry& entry : AvailableModels) {
		if (FileSystem::exists(entry.path))
			m_models.push_back(entry);
	}
	if (m_models.empty())
		CATALYST_WARN("Hiç glTF modeli bulunamadı (sandbox/assets/models); sahnede yalnızca primitive'ler olacak.");
	else
		loadModel(device, m_models.size() - 1);
}

void DemoAssets::destroy(RHI::Device& device) {
	m_model.destroy(device);
	for (Material* material : { &ground, &red, &blue, &green, &gold, &missing })
		material->destroy(device);
	for (Mesh* mesh : { &plane, &cube, &sphere, &capsule })
		mesh->destroy(device);
	device.destroyTexture(m_groundTexture);
}

void DemoAssets::onDeviceRecreated(RHI::Device& device) {
	m_model.reupload(device);
}

bool DemoAssets::loadModel(RHI::Device& device, size_t index) {
	if (index >= m_models.size())
		return false;
	m_model.destroy(device);
	m_modelIndex = index;
	std::string error;
	if (!m_model.load(device, m_defaults, m_models[index].path, &error)) {
		CATALYST_ERROR("Model yüklenemedi ({0}): {1}", m_models[index].path, error);
		return false;
	}
	return true;
}

// --- Sahne ---

namespace {
	Entity addShape(Scene& scene, std::string_view name, const Mesh& mesh, const Material& material, const Vector3& position,
		Entity parent = {}) {
		const Entity entity = scene.createEntity(name, parent);
		entity.getTransform().position = position;
		MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
		renderer.mesh = &mesh;
		renderer.materials = { &material };
		return entity;
	}
}

Entity addModelToScene(Scene& scene, const DemoAssets& assets, bool normalizeSize) {
	const Model& model = assets.getModel();
	if (!model.isValid())
		return {};
	const Entity root = scene.createEntity("Model");
	root.addComponent<Rotator>().speed = 20.0f;
	// Lantern ~25 birim, DamagedHelmet ~2 birim: ~2 birim boyuna ölçeklenir, tabanının ortası orijine oturtulur.
	const AABB& bounds = model.getBounds();
	const glm::vec3 size = bounds.max - bounds.min;
	const float scale = normalizeSize ? 2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f }) : 1.0f;
	root.getTransform().scale = Vector3(scale);
	const Entity pivot = model.instantiate(scene, root);
	const glm::vec3 center = bounds.getCenter();
	pivot.getTransform().position = { -center.x, -bounds.min.y, -center.z };
	return root;
}

void buildDemoScene(Scene& scene, const DemoAssets& assets) {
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

	addShape(scene, "Zemin", assets.plane, assets.ground, Vector3::zero);
	addModelToScene(scene, assets);

	addShape(scene, "Kırmızı Küp", assets.cube, assets.red, { -2.6f, 0.5f, 0.4f });
	addShape(scene, "Mavi Küre", assets.sphere, assets.blue, { 2.5f, 0.6f, 0.6f }).addComponent<Bobber>();
	addShape(scene, "Yeşil Kapsül", assets.capsule, assets.green, { -1.4f, 0.7f, -2.2f });
	// Eşit olmayan ölçek: normaller normal matrisiyle doğru dönüşmeli.
	const Entity squashed = addShape(scene, "Eksik Texture", assets.cube, assets.missing, { 1.6f, 0.4f, -2.4f });
	squashed.getTransform().rotation = Quaternion::angleAxis(30.0f, Vector3::up);
	squashed.getTransform().scale = { 1.6f, 0.8f, 0.8f };

	// Dönen platform: çocukları (ve onların çocukları) parent'la birlikte döner. Platformun kendisi ölçeksiz:
	// ölçek çocuklara da geçeceği için yassı taban ayrı bir çocuk.
	const Entity platform = scene.createEntity("Döner Platform");
	platform.getTransform().position = { -4.3f, 0.0f, -3.4f };
	platform.addComponent<Rotator>().speed = 45.0f;
	const Entity base = addShape(scene, "Taban", assets.cube, assets.gold, { 0.0f, 0.1f, 0.0f }, platform);
	base.getTransform().scale = { 3.2f, 0.2f, 3.2f };
	for (int i = 0; i < 4; ++i) {
		const float angle = 90.0f * static_cast<float>(i);
		const Vector3 offset = Quaternion::angleAxis(angle, Vector3::up) * Vector3(1.15f, 0.0f, 0.0f);
		const Material& material = i % 2 == 0 ? assets.red : assets.blue;
		addShape(scene, std::format("Sütun {}", i + 1), assets.capsule, material, offset + Vector3(0.0f, 0.9f, 0.0f), platform);
	}
	// Torun: kendi Rotator'ı olan bir kol ve ucundaki küre; platformla birlikte ve kendi ekseni etrafında döner.
	const Entity arm = scene.createEntity("Kol", platform);
	arm.getTransform().position = { 0.0f, 2.1f, 0.0f };
	Rotator& armRotator = arm.addComponent<Rotator>();
	armRotator.speed = -120.0f;
	addShape(scene, "Uydu", assets.sphere, assets.green, { 1.0f, 0.0f, 0.0f }, arm).getTransform().scale = Vector3(0.4f);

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

void buildStressScene(Scene& scene, const DemoAssets& assets, uint32_t size) {
	const Entity sun = scene.createEntity("Güneş");
	Light& light = sun.addComponent<Light>();
	light.type = LightType::Directional;
	light.intensity = 2.5f;
	sun.getTransform().rotation = Quaternion::lookRotation({ -0.35f, -1.0f, -0.45f });
	const Entity camera = scene.createEntity("Ana Kamera");
	camera.addComponent<Camera>();
	camera.getTransform().position = { 0.0f, 12.0f, 18.0f };
	camera.getTransform().lookAt(Vector3::zero);

	const Material* materials[] = { &assets.red, &assets.blue, &assets.green };
	const float spacing = 0.3f;
	for (uint32_t y = 0; y < size; ++y) {
		for (uint32_t x = 0; x < size; ++x) {
			const Entity entity = scene.createEntity("Küp");
			Transform& transform = entity.getTransform();
			transform.position = { (static_cast<float>(x) - static_cast<float>(size) * 0.5f) * spacing, 0.1f,
				(static_cast<float>(y) - static_cast<float>(size) * 0.5f) * spacing };
			transform.scale = Vector3(0.2f);
			MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
			renderer.mesh = &assets.cube;
			renderer.materials = { materials[(x + y) % 3] };
		}
	}
}
