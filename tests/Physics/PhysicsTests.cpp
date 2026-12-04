#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/SceneHost.h"

#include <cmath>

using namespace Catalyst;

// Fizik (roadmap 9.1): Jolt, sabit adım, RigidBody ve collider'lar.

namespace PhysicsTestTypes {
	class FixedCounter : public Behaviour {
	public:
		int fixedUpdates = 0;
		int updates = 0;
		void onFixedUpdate(Timestep) override { ++fixedUpdates; }
		void onUpdate(Timestep) override { ++updates; }
	};

	// Script'lerin gördüğü süreyi toplar.
	class TimeProbe : public Behaviour {
	public:
		float updateTime = 0.0f;
		float fixedTime = 0.0f;
		int updates = 0;
		void onFixedUpdate(Timestep ts) override { fixedTime += ts; }
		void onUpdate(Timestep ts) override {
			updateTime += ts;
			++updates;
		}
	};
}

using namespace PhysicsTestTypes;

namespace {
	constexpr float Frame = 1.0f / 60.0f;

	// Üst yüzü y = 0'da, 40 x 40 statik zemin (RigidBody'siz collider).
	Entity createGround(Scene& scene) {
		const Entity ground = scene.createEntity("Zemin");
		ground.getTransform().position = Vector3(0.0f, -0.5f, 0.0f);
		ground.addComponent<BoxCollider>().size = Vector3(40.0f, 1.0f, 40.0f);
		return ground;
	}

	void run(Scene& scene, float seconds, float frame = Frame) {
		for (float t = 0.0f; t < seconds; t += frame)
			SceneHost::updateRuntime(scene, frame);
	}
}

TEST_SUITE("Physics") {
	TEST_CASE("düşen küp zemine oturur; collider'ı olmayan statik nesne yoktur") {
		Scene scene;
		createGround(scene);
		const Entity cube = scene.createEntity("Küp");
		cube.getTransform().position = Vector3(0.0f, 5.0f, 0.0f);
		cube.addComponent<BoxCollider>();
		cube.addComponent<RigidBody>();
		scene.createEntity("Boş");	// fizik bileşeni yok: gövdesi de yok

		SceneHost::updateRuntime(scene, Frame);
		REQUIRE(SceneHost::getPhysics(scene) != nullptr);
		CHECK(SceneHost::getPhysics(scene)->getBodyCount() == 2);
		// Görüntü bir adım geriden gelir (iki adım arasında yumuşatma): ilk adımın sonunda başlangıç pozu.
		CHECK(cube.getTransform().position.y == 5.0f);
		SceneHost::updateRuntime(scene, Frame);
		CHECK(cube.getTransform().position.y < 5.0f);	// düşmeye başladı

		run(scene, 4.0f);
		const Vector3 position = cube.getTransform().position;
		CHECK(std::abs(position.y - 0.5f) < 0.006f);	// üst yüzü y=0 olan zeminin üstünde (en çok 5 mm gömülme)
		CHECK(std::abs(position.x) < 0.01f);
		CHECK(cube.getComponent<RigidBody>()->getVelocity().length() < 0.05f);
		CHECK(SceneHost::getPhysics(scene)->getActiveBodyCount() == 0);	// durunca uyur

		SceneHost::stopRuntime(scene);
		CHECK(SceneHost::getPhysics(scene) == nullptr);
	}

	TEST_CASE("yüksek frame hızında (144 FPS) düşüş aynı: yumuşatma gövdeyi geri çekmez") {
		Scene scene;
		createGround(scene);
		const Entity cube = scene.createEntity("Küp");
		cube.getTransform().position = Vector3(0.0f, 4.0f, 0.0f);
		cube.addComponent<BoxCollider>();
		cube.addComponent<RigidBody>();
		run(scene, 1.0f, 1.0f / 144.0f);
		CHECK(std::abs(cube.getTransform().position.y - 0.5f) < 0.01f);
	}

	TEST_CASE("sabit adım: onFixedUpdate frame hızından bağımsız; yavaş frame'de en çok 4 adım") {
		Scene scene;
		FixedCounter& counter = scene.createEntity("Sayaç").addComponent<FixedCounter>();
		SceneHost::updateRuntime(scene, Frame);	// onCreate (ilk frame)
		SceneHost::updateRuntime(scene, Frame);	// onStart
		counter.fixedUpdates = 0;
		counter.updates = 0;
		for (int i = 0; i < 20; ++i)
			SceneHost::updateRuntime(scene, 0.05f);	// 1 sn, frame başına 3 adım
		CHECK(counter.updates == 20);
		CHECK(std::abs(counter.fixedUpdates - 60) <= 1);
		counter.fixedUpdates = 0;
		SceneHost::updateRuntime(scene, 1.0f);	// takılma: 60 değil 4 adım
		CHECK(counter.fixedUpdates == 4);
	}

	TEST_CASE("zaman ölçeği: 0'da oyun durur (script'lere 0, fizik adımı yok), 0.5'te yarı hız; her oyun 1 ile başlar") {
		Scene scene;
		createGround(scene);
		const Entity box = scene.createEntity("Kutu");
		box.getTransform().position = Vector3(0.0f, 5.0f, 0.0f);
		box.addComponent<BoxCollider>();
		box.addComponent<RigidBody>();
		TimeProbe& probe = box.addComponent<TimeProbe>();
		Time::setTimeScale(3.0f);
		SceneHost::updateRuntime(scene, Frame);	// startRuntime ölçeği 1'e çeker
		CHECK(Time::getTimeScale() == 1.0f);
		SceneHost::updateRuntime(scene, Frame);

		Time::setTimeScale(0.0f);
		probe.updateTime = probe.fixedTime = 0.0f;
		probe.updates = 0;
		const float y = box.getTransform().position.y;
		run(scene, 0.5f);
		CHECK(probe.updates >= 29);		// onUpdate yine çağrılır (arayüz, menü), süre 0
		CHECK(probe.updateTime == 0.0f);
		CHECK(probe.fixedTime == 0.0f);
		CHECK(box.getTransform().position.y == y);
		CHECK(Time::getDeltaTime().getSeconds() == 0.0f);

		Time::setTimeScale(0.5f);
		run(scene, 1.0f);
		CHECK(probe.updateTime == doctest::Approx(0.5f).epsilon(0.05));
		CHECK(probe.fixedTime == doctest::Approx(0.5f).epsilon(0.05));
		CHECK(box.getTransform().position.y < y);

		// Sınırlar: negatif 0, sayı olmayan 1, en çok MaxTimeScale.
		Time::setTimeScale(-2.0f);
		CHECK(Time::getTimeScale() == 0.0f);
		Time::setTimeScale(std::nanf(""));
		CHECK(Time::getTimeScale() == 1.0f);
		Time::setTimeScale(1.0e6f);
		CHECK(Time::getTimeScale() == Time::MaxTimeScale);
		Time::setTimeScale(1.0f);
	}

	TEST_CASE("sekme, itme, yerçekimi kapalı") {
		Scene scene;
		createGround(scene);
		const Entity ball = scene.createEntity("Top");
		ball.getTransform().position = Vector3(-3.0f, 3.0f, 0.0f);
		ball.addComponent<SphereCollider>();
		ball.addComponent<RigidBody>().bounciness = 1.0f;

		const Entity floating = scene.createEntity("Uçan");
		floating.getTransform().position = Vector3(3.0f, 2.0f, 0.0f);
		floating.addComponent<BoxCollider>();
		RigidBody& floatingBody = floating.addComponent<RigidBody>();
		floatingBody.useGravity = false;
		floatingBody.mass = 2.0f;

		bool bounced = false;
		float previousY = 3.0f;
		for (int i = 0; i < 120; ++i) {
			SceneHost::updateRuntime(scene, Frame);
			const float y = ball.getTransform().position.y;
			bounced |= y > previousY + 1.0e-4f;
			previousY = y;
		}
		CHECK(bounced);
		CHECK(floating.getTransform().position.y == doctest::Approx(2.0f));

		// İtme (kütle 2, 10 N·s): hız 5 m/s
		floating.getComponent<RigidBody>()->addForce(Vector3(0.0f, 10.0f, 0.0f), ForceMode::Impulse);
		SceneHost::updateRuntime(scene, Frame);
		CHECK(floating.getComponent<RigidBody>()->getVelocity().y == doctest::Approx(5.0f).epsilon(0.02));
	}

	TEST_CASE("trigger içinden geçilir; collider'sız RigidBody düşer") {
		Scene scene;
		const Entity trigger = scene.createEntity("Tetik");
		trigger.addComponent<BoxCollider>().isTrigger = true;
		trigger.getComponent<BoxCollider>()->size = Vector3(10.0f, 1.0f, 10.0f);
		const Entity faller = scene.createEntity("Düşen");
		faller.getTransform().position = Vector3(0.0f, 3.0f, 0.0f);
		faller.addComponent<SphereCollider>();
		faller.addComponent<RigidBody>();
		const Entity ghost = scene.createEntity("Şekilsiz");
		ghost.getTransform().position = Vector3(5.0f, 10.0f, 0.0f);
		ghost.addComponent<RigidBody>();
		run(scene, 1.5f);
		CHECK(faller.getTransform().position.y < -2.0f);	// tetikte durmadı
		// Collider'sız: serbest düşüş (1.5 sn'de ~11 m; sönümle biraz az)
		CHECK(ghost.getTransform().position.y < 10.0f - 8.0f);
	}

	TEST_CASE("script'in taşıdığı nesne ışınlanır; çalışırken bileşen eklenir ve silinir; silinen nesnenin gövdesi gider") {
		Scene scene;
		createGround(scene);
		const Entity cube = scene.createEntity("Küp");
		cube.getTransform().position = Vector3(0.0f, 0.5f, 0.0f);
		cube.addComponent<BoxCollider>();
		cube.addComponent<RigidBody>();
		run(scene, 0.5f);
		PhysicsWorld* physics = SceneHost::getPhysics(scene);
		REQUIRE(physics != nullptr);
		CHECK(physics->getBodyCount() == 2);

		// Script gibi: Transform'u değiştir (fizik üzerine yazmaz, gövde oraya gider)
		cube.getTransform().position = Vector3(10.0f, 5.0f, 0.0f);
		SceneHost::updateRuntime(scene, Frame);
		SceneHost::updateRuntime(scene, Frame);
		CHECK(cube.getTransform().position.x == doctest::Approx(10.0f));
		CHECK(cube.getTransform().position.y < 5.0f);	// oradan düşüyor
		CHECK(cube.getTransform().position.y > 4.9f);

		// Çalışırken eklenen
		const Entity late = scene.createEntity("Sonradan");
		late.getTransform().position = Vector3(-5.0f, 3.0f, 0.0f);
		late.addComponent<SphereCollider>();
		late.addComponent<RigidBody>().setVelocity(Vector3(0.0f, 0.0f, -2.0f));	// gövde kurulunca uygulanır
		SceneHost::updateRuntime(scene, Frame);
		CHECK(physics->getBodyCount() == 3);
		CHECK(late.getComponent<RigidBody>()->getVelocity().z == doctest::Approx(-2.0f).epsilon(0.05));

		// Bileşen silinince: RigidBody gidince statik gövde olur; collider da gidince gövde kalmaz
		late.removeComponent<RigidBody>();
		SceneHost::updateRuntime(scene, Frame);
		CHECK(physics->getBodyCount() == 3);
		late.removeComponent<SphereCollider>();
		SceneHost::updateRuntime(scene, Frame);
		CHECK(physics->getBodyCount() == 2);

		scene.destroy(cube);
		SceneHost::updateRuntime(scene, Frame);
		CHECK(physics->getBodyCount() == 1);
	}

	TEST_CASE("Play kopyası çalışır, düzenlenen sahne değişmez; Simulate script çalıştırmaz") {
		Scene edited;
		createGround(edited);
		const Entity cube = edited.createEntity("Küp");
		cube.getTransform().position = Vector3(0.0f, 3.0f, 0.0f);
		cube.addComponent<BoxCollider>();
		cube.addComponent<RigidBody>();
		FixedCounter& counter = cube.addComponent<FixedCounter>();

		std::unique_ptr<Scene> playing = SceneHost::copy(edited);
		run(*playing, 1.0f);
		CHECK(playing->findByName("Küp").getTransform().position.y < 1.0f);
		CHECK(cube.getTransform().position.y == 3.0f);
		CHECK(SceneHost::getPhysics(edited) == nullptr);

		std::unique_ptr<Scene> simulated = SceneHost::copy(edited);
		for (int i = 0; i < 60; ++i)
			SceneHost::updateSimulation(*simulated, Frame);
		const Entity simulatedCube = simulated->findByName("Küp");
		CHECK(simulatedCube.getTransform().position.y < 1.0f);
		CHECK(simulatedCube.getComponent<FixedCounter>()->fixedUpdates == 0);
		CHECK(counter.fixedUpdates == 0);
	}
}
