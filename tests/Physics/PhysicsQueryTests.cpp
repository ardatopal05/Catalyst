#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Asset/EditorAssetManager.h"
#include "Physics/PhysicsSettings.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"

#include <cmath>
#include <string>
#include <vector>

using namespace Catalyst;

// Fizik 9.1b: temas olayları, sorgular, katmanlar, MeshCollider, ayar dosyaları.

namespace PhysicsQueryTestTypes {
	// Gelen olayları sayar ve son çarpışmayı saklar.
	class ContactRecorder : public Behaviour {
	public:
		int collisionEnter = 0, collisionStay = 0, collisionExit = 0;
		int triggerEnter = 0, triggerStay = 0, triggerExit = 0;
		Collision lastEnter;
		Entity lastTrigger;
		bool exitOtherValid = true;
		void onCollisionEnter(const Collision& collision) override {
			++collisionEnter;
			lastEnter = collision;
		}
		void onCollisionStay(const Collision&) override { ++collisionStay; }
		void onCollisionExit(const Collision&) override { ++collisionExit; }
		void onTriggerEnter(Entity other) override {
			++triggerEnter;
			lastTrigger = other;
		}
		void onTriggerStay(Entity) override { ++triggerStay; }
		void onTriggerExit(Entity other) override {
			++triggerExit;
			exitOtherValid = other.isValid();
		}
	};

	// onUpdate'te kullanıcı API'siyle ışın atar (Physics:: oyun çalışırken çalışır).
	class GroundProbe : public Behaviour {
	public:
		bool grounded = false;
		float distance = -1.0f;
		std::string hitName;
		void onUpdate(Timestep) override {
			RaycastHit hit;
			grounded = Physics::raycast(getTransform().position, Vector3::down, hit, 10.0f);
			distance = grounded ? hit.distance : -1.0f;
			hitName = grounded ? hit.entity.getName() : std::string();
		}
	};
}

using namespace PhysicsQueryTestTypes;

namespace {
	constexpr float Frame = 1.0f / 60.0f;

	Entity createGround(Scene& scene) {
		const Entity ground = scene.createEntity("Zemin");
		ground.getTransform().position = Vector3(0.0f, -0.5f, 0.0f);
		ground.addComponent<BoxCollider>().size = Vector3(40.0f, 1.0f, 40.0f);
		return ground;
	}

	Entity createBox(Scene& scene, const char* name, const Vector3& position, bool dynamic) {
		const Entity box = scene.createEntity(name);
		box.getTransform().position = position;
		box.addComponent<BoxCollider>();
		if (dynamic)
			box.addComponent<RigidBody>();
		return box;
	}

	void run(Scene& scene, float seconds) {
		for (float t = 0.0f; t < seconds; t += Frame)
			SceneHost::updateRuntime(scene, Frame);
	}

	// Testin değiştirdiği proje ayarlarını geri koyar.
	struct ProjectSettingsGuard {
		PhysicsSettings physics = PhysicsSettings::getProject();
		Layers::Names layers = Layers::get();
		~ProjectSettingsGuard() {
			PhysicsSettings::setProject(physics);
			Layers::set(layers);
		}
	};

	struct AssetManagerGuard {
		EditorAssetManager assets{ nullptr, nullptr };
		AssetManager* previous = AssetManager::getCurrent();
		AssetManagerGuard() { AssetManager::setCurrent(&assets); }
		~AssetManagerGuard() { AssetManager::setCurrent(previous); }
	};
}

TEST_SUITE("PhysicsEvents") {
	TEST_CASE("çarpışma: Enter bir kez, Stay sürer, uyuyunca Exit gelmez; ayrılınca Exit") {
		Scene scene;
		const Entity ground = createGround(scene);
		const Entity cube = createBox(scene, "Küp", Vector3(0.0f, 3.0f, 0.0f), true);
		ContactRecorder& recorder = cube.addComponent<ContactRecorder>();

		run(scene, 4.0f);
		CHECK(recorder.collisionEnter == 1);
		CHECK(recorder.collisionStay > 5);
		CHECK(recorder.collisionExit == 0);
		CHECK(recorder.triggerEnter == 0);
		CHECK(recorder.lastEnter.other == ground);
		CHECK(recorder.lastEnter.normal.y > 0.9f);				// zeminden küpe doğru
		CHECK(recorder.lastEnter.relativeVelocity.y < -3.0f);	// zemine göre aşağı (~6 m/sn)
		CHECK(std::abs(recorder.lastEnter.point.y) < 0.1f);
		REQUIRE(SceneHost::getPhysics(scene) != nullptr);
		CHECK(SceneHost::getPhysics(scene)->getActiveBodyCount() == 0);	// uyuyor: temas yine de sürüyor sayılır

		// Uyurken Stay gelmez
		const int stays = recorder.collisionStay;
		run(scene, 0.5f);
		CHECK(recorder.collisionStay == stays);
		CHECK(recorder.collisionExit == 0);

		// Script küpü yukarı taşıdı: ayrıldı
		cube.getTransform().position = Vector3(0.0f, 5.0f, 0.0f);
		run(scene, 0.2f);
		CHECK(recorder.collisionExit == 1);
		// Yeniden düşüp değince yeni bir Enter
		run(scene, 2.0f);
		CHECK(recorder.collisionEnter == 2);
	}

	TEST_CASE("tetikleyici: içinden geçen için Enter ve Exit; içinde uyuyan için Exit yok; silinen için Exit") {
		Scene scene;
		createGround(scene);
		// Havada bir tetik bölgesi: düşen top içinden geçer
		const Entity zone = scene.createEntity("Bölge");
		zone.getTransform().position = Vector3(0.0f, 3.0f, 0.0f);
		BoxCollider& zoneBox = zone.addComponent<BoxCollider>();
		zoneBox.size = Vector3(2.0f, 1.0f, 2.0f);
		zoneBox.isTrigger = true;
		ContactRecorder& zoneEvents = zone.addComponent<ContactRecorder>();
		const Entity ball = scene.createEntity("Top");
		ball.getTransform().position = Vector3(0.0f, 6.0f, 0.0f);
		ball.addComponent<SphereCollider>().radius = 0.25f;
		ball.addComponent<RigidBody>();
		ContactRecorder& ballEvents = ball.addComponent<ContactRecorder>();

		// Zeminde, bir tetik bölgesinin içinde duran küp
		const Entity pad = scene.createEntity("Ped");
		pad.getTransform().position = Vector3(10.0f, 0.5f, 0.0f);
		BoxCollider& padBox = pad.addComponent<BoxCollider>();
		padBox.size = Vector3(3.0f, 3.0f, 3.0f);
		padBox.isTrigger = true;
		ContactRecorder& padEvents = pad.addComponent<ContactRecorder>();
		const Entity resting = createBox(scene, "Duran", Vector3(10.0f, 1.0f, 0.0f), true);

		run(scene, 4.0f);
		CHECK(zoneEvents.triggerEnter == 1);
		CHECK(zoneEvents.triggerExit == 1);
		CHECK(zoneEvents.lastTrigger == ball);
		CHECK(zoneEvents.collisionEnter == 0);
		CHECK(ballEvents.triggerEnter == 1);			// iki taraf da alır
		CHECK(ballEvents.collisionEnter == 1);			// sonra zemine çarptı
		CHECK(ball.getTransform().position.y < 0.5f);	// tetikte durmadı

		CHECK(padEvents.triggerEnter == 1);
		CHECK(padEvents.triggerExit == 0);				// içinde uyuyor
		CHECK(padEvents.triggerStay > 0);

		scene.destroy(resting);
		run(scene, 0.1f);
		CHECK(padEvents.triggerExit == 1);
		CHECK_FALSE(padEvents.exitOtherValid);			// silinmiş: geçersiz entity
	}

	TEST_CASE("bir nesnede trigger ve katı collider birlikte: trigger parçadan geçilir, katı parçada durulur") {
		Scene scene;
		const Entity post = scene.createEntity("Direk");
		post.addComponent<BoxCollider>();								// katı, 1 x 1 x 1 (y: -0.5..0.5)
		SphereCollider& aura = post.addComponent<SphereCollider>();	// tetik, yarıçap 3
		aura.radius = 3.0f;
		aura.isTrigger = true;
		ContactRecorder& postEvents = post.addComponent<ContactRecorder>();
		const Entity ball = scene.createEntity("Top");
		ball.getTransform().position = Vector3(0.0f, 6.0f, 0.0f);
		ball.addComponent<SphereCollider>().radius = 0.25f;
		ball.addComponent<RigidBody>();

		run(scene, 3.0f);
		CHECK(ball.getTransform().position.y == doctest::Approx(0.75f).epsilon(0.02));	// kutunun üstünde
		// Aynı çift: önce tetik parçası (trigger olayı), sonra katı parça (çarpışma olayı); ikisi ayrı sayılır
		CHECK(postEvents.triggerEnter == 1);
		CHECK(postEvents.collisionEnter == 1);
		CHECK(postEvents.triggerExit == 0);	// top hâlâ tetik küresinin içinde
	}
}

TEST_SUITE("PhysicsQueries") {
	TEST_CASE("raycast: en yakın nesne, normal, uzaklık; katman maskesi; içinden başlanan collider görülmez; tetikler") {
		ProjectSettingsGuard guard;
		Layers::Names names = Layers::getDefaults();
		names[3] = "Kutular";
		Layers::set(names);

		Scene scene;
		const Entity ground = createGround(scene);
		const Entity cube = createBox(scene, "Küp", Vector3(0.0f, 0.5f, 0.0f), false);
		cube.setLayer(LayerMask::nameToLayer("Kutular"));
		const Entity zone = scene.createEntity("Tetik");
		zone.getTransform().position = Vector3(0.0f, 3.0f, 0.0f);
		zone.addComponent<BoxCollider>().isTrigger = true;
		const Entity hidden = createBox(scene, "Gizli", Vector3(5.0f, 0.5f, 0.0f), false);
		hidden.setLayer(LayerMask::IgnoreRaycast);
		SceneHost::updateRuntime(scene, Frame);
		PhysicsWorld* world = SceneHost::getPhysics(scene);
		REQUIRE(world != nullptr);
		const PhysicsWorld::CurrentScope scope(world);

		RaycastHit hit;
		REQUIRE(Physics::raycast(Vector3(0.0f, 5.0f, 0.0f), Vector3(0.0f, -2.0f, 0.0f), hit));	// yönün boyu önemsiz
		CHECK(hit.entity == cube);
		CHECK(hit.point.y == doctest::Approx(1.0f).epsilon(0.001));
		CHECK(hit.normal.y == doctest::Approx(1.0f).epsilon(0.001));
		CHECK(hit.distance == doctest::Approx(4.0f).epsilon(0.001));

		// Tetik varsayılanda görülmez; hitTriggers ile görülür
		REQUIRE(Physics::raycast(Vector3(0.0f, 5.0f, 0.0f), Vector3::down, hit, 10.0f, LayerMask::defaultRaycast(), true));
		CHECK(hit.entity == zone);

		// Maske: kutular hariç -> zemin
		REQUIRE(Physics::raycast(Vector3(0.0f, 5.0f, 0.0f), Vector3::down, hit, 10.0f, ~LayerMask::get("Kutular")));
		CHECK(hit.entity == ground);
		CHECK(hit.point.y == doctest::Approx(0.0f).epsilon(0.001));
		// Yalnızca kutular, menzil kısa
		CHECK_FALSE(Physics::raycast(Vector3(0.0f, 5.0f, 0.0f), Vector3::down, 3.5f, LayerMask::get("Kutular")));
		CHECK(Physics::raycast(Vector3(0.0f, 5.0f, 0.0f), Vector3::down, 4.5f, LayerMask::get("Kutular")));

		// Küpün içinden başlayan ışın küpü görmez (Unity gibi)
		REQUIRE(Physics::raycast(Vector3(0.0f, 0.5f, 0.0f), Vector3::down, hit));
		CHECK(hit.entity == ground);
		CHECK(hit.distance == doctest::Approx(0.5f).epsilon(0.001));

		// "Ignore Raycast" katmanı varsayılan maskede yok
		REQUIRE(Physics::raycast(Vector3(5.0f, 5.0f, 0.0f), Vector3::down, hit));
		CHECK(hit.entity == ground);
		CHECK(Physics::raycast(Vector3(5.0f, 5.0f, 0.0f), Vector3::down, hit, 10.0f, LayerMask::everything()));
		CHECK(hit.entity == hidden);

		// raycastAll: yakından uzağa, her nesne bir kez
		const std::vector<RaycastHit> all = Physics::raycastAll(Vector3(0.0f, 5.0f, 0.0f), Vector3::down, 10.0f, LayerMask::defaultRaycast(), true);
		REQUIRE(all.size() == 3);
		CHECK(all[0].entity == zone);
		CHECK(all[1].entity == cube);
		CHECK(all[2].entity == ground);
	}

	TEST_CASE("sphereCast, boxCast, overlapSphere, overlapBox") {
		Scene scene;
		const Entity ground = createGround(scene);
		const Entity cube = createBox(scene, "Küp", Vector3(0.0f, 0.5f, 0.0f), false);
		const Entity far = createBox(scene, "Uzak", Vector3(8.0f, 0.5f, 0.0f), false);
		SceneHost::updateRuntime(scene, Frame);
		const PhysicsWorld::CurrentScope scope(SceneHost::getPhysics(scene));

		RaycastHit hit;
		REQUIRE(Physics::sphereCast(Vector3(0.0f, 5.0f, 0.0f), 0.5f, Vector3::down, hit));
		CHECK(hit.entity == cube);
		CHECK(hit.distance == doctest::Approx(3.5f).epsilon(0.01));	// 5 - 1 (küpün üstü) - 0.5
		CHECK(hit.normal.y > 0.99f);
		CHECK(hit.point.y == doctest::Approx(1.0f).epsilon(0.01));

		// Başlangıçta değilen nesne sayılmaz: küpe değen küre aşağı süpürülünce zemine çarpmaz (küp arada) ama yandan geçer
		REQUIRE(Physics::boxCast(Vector3(2.0f, 3.0f, 0.0f), Vector3(1.0f, 1.0f, 1.0f), Quaternion::identity, Vector3::down, hit));
		CHECK(hit.entity == ground);
		CHECK(hit.distance == doctest::Approx(2.5f).epsilon(0.01));

		std::vector<Entity> near = Physics::overlapSphere(Vector3(0.0f, 0.5f, 0.0f), 1.0f);
		CHECK(near.size() == 2);	// küp ve zemin
		CHECK(std::find(near.begin(), near.end(), cube) != near.end());
		CHECK(std::find(near.begin(), near.end(), far) == near.end());
		const std::vector<Entity> inBox = Physics::overlapBox(Vector3(8.0f, 2.0f, 0.0f), Vector3(1.0f, 2.2f, 1.0f));
		REQUIRE(inBox.size() == 1);
		CHECK(inBox[0] == far);
		CHECK(Physics::overlapSphere(Vector3(0.0f, 10.0f, 0.0f), 1.0f).empty());
		(void)ground;
	}

	TEST_CASE("kullanıcı API'si oyun çalışırken: script'in ışını; oyun dışında boş sonuç") {
		Scene scene;
		createGround(scene);
		const Entity player = scene.createEntity("Oyuncu");
		player.getTransform().position = Vector3(0.0f, 1.0f, 0.0f);
		GroundProbe& probe = player.addComponent<GroundProbe>();
		run(scene, 0.1f);
		CHECK(probe.grounded);
		CHECK(probe.hitName == "Zemin");
		CHECK(probe.distance == doctest::Approx(1.0f).epsilon(0.001));
		CHECK(PhysicsWorld::getCurrent() == nullptr);	// güncelleme dışında dünya yok
		CHECK_FALSE(Physics::raycast(Vector3(0.0f, 1.0f, 0.0f), Vector3::down));
		CHECK(Physics::getGravity().y == doctest::Approx(-9.81f));
	}
}

TEST_SUITE("PhysicsLayers") {
	TEST_CASE("çarpışma matrisi: çarpışmayan katmanlar içinden geçer; katman değişince gövde yeniden kurulur") {
		ProjectSettingsGuard guard;
		PhysicsSettings settings;
		settings.setCollision(0, 4, false);
		CHECK_FALSE(settings.canCollide(4, 0));	// simetrik
		CHECK(settings.canCollide(4, 4));
		PhysicsSettings::setProject(settings);

		Scene scene;
		createGround(scene);
		const Entity ghost = createBox(scene, "Hayalet", Vector3(0.0f, 2.0f, 0.0f), true);
		ghost.setLayer(4);
		const Entity solid = createBox(scene, "Katı", Vector3(3.0f, 2.0f, 0.0f), true);
		run(scene, 1.5f);
		CHECK(ghost.getTransform().position.y < -2.0f);
		CHECK(solid.getTransform().position.y == doctest::Approx(0.5f).epsilon(0.02));

		// Hayaleti geri koyup varsayılan katmana al: artık zemine oturur
		ghost.setLayer(LayerMask::Default);
		ghost.getTransform().position = Vector3(0.0f, 2.0f, 0.0f);
		ghost.getComponent<RigidBody>()->setVelocity(Vector3::zero);
		run(scene, 2.0f);
		CHECK(ghost.getTransform().position.y == doctest::Approx(0.5f).epsilon(0.02));

		// Ayarlarda yerçekimi
		CHECK(SceneHost::getPhysics(scene)->getGravity().y == doctest::Approx(-9.81f));
	}

	TEST_CASE("katman: kopyalanır ve sahne dosyasında saklanır; geçersiz değer reddedilir") {
		Scene scene;
		const Entity entity = scene.createEntity("E");
		entity.setLayer(7);
		entity.setLayer(40);	// uyarı, değişmez
		CHECK(entity.getLayer() == 7);
		const std::unique_ptr<Scene> copy = SceneHost::copy(scene);
		CHECK(copy->findByName("E").getLayer() == 7);
		const std::string text = SceneSerializer::serialize(scene);
		CHECK(text.find("layer: 7") != std::string::npos);
		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, text));
		CHECK(loaded.findByName("E").getLayer() == 7);
		// Varsayılan katman dosyaya yazılmaz
		entity.setLayer(0);
		CHECK(SceneSerializer::serialize(scene).find("layer:") == std::string::npos);
	}

	TEST_CASE("ayar dosyaları: fizik ve katmanlar gidip gelir; hazır katman adları değişmez") {
		ProjectSettingsGuard guard;
		PhysicsSettings settings;
		settings.gravity = Vector3(0.0f, -20.0f, 1.0f);
		settings.fixedTimestep = 1.0f / 120.0f;
		settings.maxStepsPerFrame = 6;
		settings.setCollision(2, 5, false);
		settings.setCollision(3, 3, false);
		const std::optional<PhysicsSettings> read = PhysicsSettings::deserialize(PhysicsSettings::serialize(settings));
		REQUIRE(read.has_value());
		CHECK(*read == settings);
		// Geçersiz değerler düzeltilir
		const std::optional<PhysicsSettings> clamped = PhysicsSettings::deserialize("fixedTimestep: -1\nmaxStepsPerFrame: 100\n");
		REQUIRE(clamped.has_value());
		CHECK(clamped->fixedTimestep == doctest::Approx(1.0f / 60.0f));
		CHECK(clamped->maxStepsPerFrame == 16);

		Layers::Names names = Layers::getDefaults();
		names[0] = "Değişmez";
		names[8] = "Düşman";
		names[31] = "Son";
		const std::optional<Layers::Names> layers = Layers::deserialize(Layers::serialize(names));
		REQUIRE(layers.has_value());
		CHECK((*layers)[0] == "Default");
		CHECK((*layers)[1] == "Ignore Raycast");
		CHECK((*layers)[8] == "Düşman");
		CHECK((*layers)[31] == "Son");
		Layers::set(*layers);
		CHECK(LayerMask::get("Düşman", "Son") == LayerMask((1u << 8) | (1u << 31)));
		CHECK(LayerMask::get("Yok") == LayerMask::nothing());	// uyarı
		CHECK(LayerMask::layerToName(8) == "Düşman");
		CHECK(LayerMask::nameToLayer("Default") == 0);
		CHECK(LayerMask::defaultRaycast().contains(0));
		CHECK_FALSE(LayerMask::defaultRaycast().contains(LayerMask::IgnoreRaycast));
	}
}

TEST_SUITE("MeshCollider") {
	TEST_CASE("düz mesh statik zemin olur; Dynamic'te dışbükey kullanılır; ışın mesh'in arka yüzünü görmez") {
		AssetManagerGuard assets;
		Scene scene;
		// MeshRenderer'ın düzlemi (10 x 10, +Y'ye bakar); MeshCollider'ın mesh'i boş: MeshRenderer'ınki kullanılır
		const Entity floor = scene.createEntity("Düzlem");
		floor.addComponent<MeshRenderer>().mesh = Mesh::primitive(PrimitiveType::Plane);
		floor.addComponent<MeshCollider>();
		// Küp mesh'li Dynamic gövde (dışbükey değil: otomatik dışbükey, uyarıyla)
		const Entity crate = scene.createEntity("Sandık");
		crate.getTransform().position = Vector3(0.0f, 3.0f, 0.0f);
		crate.addComponent<MeshCollider>().mesh = Mesh::primitive(PrimitiveType::Cube);
		crate.addComponent<RigidBody>();
		// Büyütülmüş, dışbükey küre mesh'i
		const Entity ball = scene.createEntity("Top");
		ball.getTransform().position = Vector3(3.0f, 3.0f, 0.0f);
		ball.getTransform().scale = Vector3(2.0f, 2.0f, 2.0f);
		MeshCollider& ballCollider = ball.addComponent<MeshCollider>();
		ballCollider.mesh = Mesh::primitive(PrimitiveType::Sphere);
		ballCollider.convex = true;
		ball.addComponent<RigidBody>().freezeRotationX = true;

		run(scene, 3.0f);
		PhysicsWorld* world = SceneHost::getPhysics(scene);
		REQUIRE(world != nullptr);
		CHECK(world->getBodyCount() == 3);
		CHECK(world->getPendingBodyCount() == 0);
		CHECK(crate.getTransform().position.y == doctest::Approx(0.5f).epsilon(0.02));
		CHECK(ball.getTransform().position.y == doctest::Approx(1.0f).epsilon(0.03));	// yarıçap 0.5 x 2

		const PhysicsWorld::CurrentScope scope(world);
		RaycastHit hit;
		REQUIRE(Physics::raycast(Vector3(-4.0f, 5.0f, 4.0f), Vector3::down, hit));
		CHECK(hit.entity == floor);
		CHECK(hit.normal.y == doctest::Approx(1.0f).epsilon(0.001));
		CHECK_FALSE(Physics::raycast(Vector3(-4.0f, -5.0f, 4.0f), Vector3::up, hit));	// arka yüz
	}

	TEST_CASE("mesh'i olmayan MeshCollider gövdesiz kalmaz: boş şekil, uyarı") {
		AssetManagerGuard assets;
		Scene scene;
		const Entity empty = scene.createEntity("Boş");
		empty.addComponent<MeshCollider>();
		SceneHost::updateRuntime(scene, Frame);
		CHECK(SceneHost::getPhysics(scene)->getBodyCount() == 1);
		CHECK(SceneHost::getPhysics(scene)->getPendingBodyCount() == 0);
	}
}
