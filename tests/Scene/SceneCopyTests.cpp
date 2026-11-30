#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

using namespace Catalyst;

namespace {
	class Spinner : public Behaviour {
	public:
		float speed = 90.0f;
		int updates = 0;
		void onUpdate(Timestep ts) override {
			++updates;
			getTransform().rotate(Vector3::up, speed * ts);
		}
	};

	Scene& buildScene(Scene& scene) {
		scene.getEnvironment().ambientIntensity = 0.7f;
		const Entity root = scene.createEntity("Platform");
		root.setTag("Döner");
		root.addComponent<Spinner>().speed = 45.0f;
		const Entity child = scene.createEntity("Lamba", root);
		child.getTransform().position = { 2.0f, 0.0f, 0.0f };
		Light& light = child.addComponent<Light>();
		light.color = Color::orange;
		light.range = 7.0f;
		const Entity camera = scene.createEntity("Kamera");
		camera.addComponent<Camera>().primary = true;
		camera.setActive(false);
		return scene;
	}
}

TEST_SUITE("SceneCopy") {
	TEST_CASE("kopya: UUID'ler, isimler, hiyerarşi ve bileşenler aynı") {
		Scene original;
		buildScene(original);
		const std::unique_ptr<Scene> copy = SceneHost::copy(original);
		REQUIRE(copy);
		CHECK(copy->getEntityCount() == original.getEntityCount());
		CHECK(copy->getEnvironment().ambientIntensity == 0.7f);

		const std::vector<Entity> roots = copy->getRootEntities();
		REQUIRE(roots.size() == 2);
		CHECK(roots[0].getName() == "Platform");
		CHECK(roots[1].getName() == "Kamera");
		CHECK(roots[0].getTag() == "Döner");
		CHECK(roots[0].getID() == original.findByName("Platform").getID());
		CHECK(copy->findByID(original.findByName("Lamba").getID()).getName() == "Lamba");
		CHECK_FALSE(roots[1].isActive());
		CHECK(roots[1].getComponent<Camera>()->primary);

		const Entity lamp = roots[0].getChild(0);
		REQUIRE(lamp.isValid());
		CHECK(lamp.getScene() == copy.get());
		CHECK(lamp.getComponent<Light>()->range == 7.0f);
		CHECK(lamp.getTransform().getWorldPosition() == Vector3(2.0f, 0.0f, 0.0f));
		REQUIRE(roots[0].hasComponent<Spinner>());
		CHECK(roots[0].getComponent<Spinner>()->speed == 45.0f);
		// Behaviour kopyası yeni sahnedeki entity'ye ait.
		CHECK(roots[0].getComponent<Spinner>()->getEntity() == roots[0]);
	}

	TEST_CASE("kopya bağımsız güncellenir; asıl sahne değişmez") {
		Scene original;
		buildScene(original);
		const std::unique_ptr<Scene> copy = SceneHost::copy(original);
		for (int i = 0; i < 4; ++i)
			SceneHost::updateRuntime(*copy, 0.5f);

		const Entity copiedPlatform = copy->findByName("Platform");
		const Entity originalPlatform = original.findByName("Platform");
		CHECK(copiedPlatform.getComponent<Spinner>()->updates == 4);
		CHECK(originalPlatform.getComponent<Spinner>()->updates == 0);
		CHECK(Quaternion::angle(copiedPlatform.getTransform().rotation, Quaternion::identity) == doctest::Approx(90.0f).epsilon(1e-3));
		CHECK(originalPlatform.getTransform().rotation == Quaternion::identity);
		// Kopyada dönen platformun çocuğu da döndü; asıldaki yerinde.
		CHECK(copy->findByName("Lamba").getTransform().getWorldPosition().z == doctest::Approx(-2.0f).epsilon(1e-3));
		CHECK(original.findByName("Lamba").getTransform().getWorldPosition() == Vector3(2.0f, 0.0f, 0.0f));

		copy->destroy(copiedPlatform);
		CHECK(original.findByName("Lamba").isValid());
		CHECK_FALSE(SceneHost::isRunning(original));
	}

	TEST_CASE("instantiate: alt ağacın bütün bileşenleriyle yeni kimlikli kopyası") {
		Scene scene;
		buildScene(scene);
		const Entity original = scene.findByName("Platform");
		const Entity clone = scene.instantiate(original);
		REQUIRE(clone.isValid());
		CHECK(clone != original);
		CHECK(clone.getName() == "Platform");
		CHECK(clone.getID() != original.getID());
		CHECK(clone.getChildCount() == 1);
		CHECK(clone.getChild(0).getComponent<Light>()->color == Color::orange);
		CHECK(clone.getComponent<Spinner>()->speed == 45.0f);
		CHECK(scene.getEntityCount() == 5);
		CHECK(scene.getRootEntities().size() == 3);

		// Çocuk instantiate edilince kopya aynı parent'ın altına gider.
		const Entity lampClone = scene.instantiate(original.getChild(0));
		CHECK(lampClone.getParent() == original);
	}

	TEST_CASE("bileşen kayıt defteri: yerleşik tipler") {
		CHECK(ComponentRegistry::getBuiltinTypes().size() == static_cast<size_t>(Detail::ComponentId::Count));
		CHECK(ComponentRegistry::find("RigidBody") != nullptr);	// fizik (Faz 9)
		CHECK(ComponentRegistry::find("CapsuleCollider")->category == "Fizik");
		const ComponentType* light = ComponentRegistry::find("Light");
		REQUIRE(light != nullptr);
		CHECK(light->id == Detail::ComponentId::Light);
		CHECK_FALSE(ComponentRegistry::get(Detail::ComponentId::Transform).removable);
		CHECK(ComponentRegistry::find("Yok") == nullptr);

		Scene scene;
		const Entity entity = scene.createEntity("E");
		entt::registry& registry = SceneHost::getRegistry(scene);
		const entt::entity handle = SceneHost::getHandle(entity);
		CHECK_FALSE(light->has(registry, handle));
		static_cast<Light*>(light->add(registry, handle))->intensity = 4.0f;
		CHECK(entity.getComponent<Light>()->intensity == 4.0f);
		light->remove(registry, handle);
		CHECK_FALSE(entity.hasComponent<Light>());
	}
}
