#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Scene/SceneHost.h"

using namespace Catalyst;

TEST_SUITE("Scene") {
	TEST_CASE("entity oluşturma: isim, UUID, Transform") {
		Scene scene("Test");
		CHECK(scene.getName() == "Test");
		CHECK(scene.getEntityCount() == 0);
		const Entity entity = scene.createEntity("Oyuncu");
		CHECK(entity.isValid());
		CHECK(static_cast<bool>(entity));
		CHECK(entity.getName() == "Oyuncu");
		CHECK(entity.getID().isValid());
		CHECK(entity.getScene() == &scene);
		CHECK(entity.getTransform().position == Vector3::zero);
		CHECK(entity.hasComponent<Transform>());
		CHECK(&entity.getTransform() == entity.getComponent<Transform>());
		CHECK(scene.getEntityCount() == 1);

		entity.setName("Kahraman");
		entity.setTag("Player");
		CHECK(entity.getName() == "Kahraman");
		CHECK(entity.getTag() == "Player");
		CHECK_FALSE(Entity().isValid());
	}

	TEST_CASE("yerleşik bileşenler: ekle, al, kaldır") {
		Scene scene;
		const Entity entity = scene.createEntity("Lamba");
		CHECK(entity.getComponent<Light>() == nullptr);
		Light& light = entity.addComponent<Light>();
		light.intensity = 3.0f;
		CHECK(entity.hasComponent<Light>());
		CHECK(entity.getComponent<Light>()->intensity == 3.0f);
		// Yerleşik bileşen ikinci kez eklenince var olan döner.
		CHECK(&entity.addComponent<Light>() == &light);
		entity.removeComponent<Light>();
		CHECK_FALSE(entity.hasComponent<Light>());
		// Transform kaldırılamaz.
		entity.removeComponent<Transform>();
		CHECK(entity.hasComponent<Transform>());

		entity.addComponent<Camera>().primary = true;
		entity.addComponent<MeshRenderer>();
		CHECK(scene.findEntitiesWith<Camera>().size() == 1);
		CHECK(scene.findEntitiesWith<MeshRenderer>().front() == entity);
		CHECK(scene.findEntitiesWith<Light>().empty());
	}

	TEST_CASE("isimle ve UUID ile bulma, silme") {
		Scene scene;
		const Entity a = scene.createEntity("A");
		const Entity b = scene.createEntity("B");
		const UUID id = b.getID();
		CHECK(scene.findByName("B") == b);
		CHECK(scene.findByID(id) == b);
		CHECK_FALSE(scene.findByName("Yok").isValid());

		scene.destroy(b);
		CHECK_FALSE(b.isValid());
		CHECK_FALSE(scene.findByID(id).isValid());
		CHECK_FALSE(scene.findByName("B").isValid());
		CHECK(scene.getEntityCount() == 1);
		CHECK(a.isValid());
		scene.destroy(b);	// ikinci kez silmek zararsız
	}

	TEST_CASE("geçersiz entity çökmez: varsayılan değerler döner") {
		const Entity invalid;
		CHECK(invalid.getName().empty());
		CHECK_FALSE(invalid.getID().isValid());
		CHECK(invalid.getComponent<Light>() == nullptr);
		CHECK(invalid.getChildren().empty());
		invalid.getTransform().position = { 1, 2, 3 };	// hiçbir şeye etkisi yok
	}

	TEST_CASE("kök entity'ler oluşturulma sırasıyla, ortam ayarları") {
		Scene scene;
		scene.createEntity("1");
		const Entity second = scene.createEntity("2");
		scene.createEntity("3");
		scene.createEntity("2.1", second);
		const std::vector<Entity> roots = scene.getRootEntities();
		REQUIRE(roots.size() == 3);
		CHECK(roots[0].getName() == "1");
		CHECK(roots[1].getName() == "2");
		CHECK(roots[2].getName() == "3");

		scene.getEnvironment().ambientIntensity = 0.8f;
		CHECK(scene.getEnvironment().ambientIntensity == 0.8f);
	}

	TEST_CASE("ana kamera: primary olan, yoksa ilk aktif kamera") {
		Scene scene;
		CHECK_FALSE(SceneHost::findMainCamera(scene).isValid());
		const Entity first = scene.createEntity("Kamera 1");
		first.addComponent<Camera>();
		const Entity second = scene.createEntity("Kamera 2");
		second.addComponent<Camera>();
		CHECK(SceneHost::findMainCamera(scene) == first);
		second.getComponent<Camera>()->primary = true;
		CHECK(SceneHost::findMainCamera(scene) == second);
		second.setActive(false);
		CHECK(SceneHost::findMainCamera(scene) == first);
	}
}
