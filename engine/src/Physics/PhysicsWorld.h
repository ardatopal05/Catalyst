#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/RigidBody.h"

#include <cstdint>
#include <memory>

namespace Catalyst {
	class Scene;

	struct PhysicsSettings {
		Vector3 gravity{ 0.0f, -9.81f, 0.0f };
		float fixedTimestep = 1.0f / 60.0f;	// fizik ve onFixedUpdate bu aralıkla
		int maxStepsPerFrame = 4;			// yavaş frame'lerde en çok bu kadar adım (fazlası atılır: oyun yavaşlar, donmaz)
	};

	// Bir sahnenin fizik dünyası (roadmap 9.1; Jolt Physics). Sahne çalışırken (Play, Simulate) vardır; SceneHost kurar ve
	// adımlar. Sahnedeki RigidBody ve collider'ları (Box/Sphere/Capsule) gövdelere eşler:
	//
	//   - collider'ı olup RigidBody'si olmayan nesne statik gövdedir; RigidBody'nin türü Static/Kinematic/Dynamic
	//   - bir nesnenin collider'ları tek şekildir (birden fazlaysa birleşik); boyutlar dünya ölçeğiyle çarpılır
	//   - bileşen eklenir, silinir, değişir ya da nesne pasifleşirse gövde bir sonraki adımda yeniden kurulur
	//   - script'in taşıdığı nesne ışınlanır; kinematik gövde Transform'unu hedef alarak hareket eder (çarptığını iter)
	//   - dinamik gövdelerin pozu adımlardan sonra Transform'a yazılır, iki adım arasında yumuşatılarak (interpolasyon)
	//
	// Jolt türleri yalnızca kaynak dosyasında; motorun geri kalanı Jolt görmez.
	class CATALYST_API PhysicsWorld {
	public:
		explicit PhysicsWorld(Scene& scene, const PhysicsSettings& settings = {});
		~PhysicsWorld();
		PhysicsWorld(const PhysicsWorld&) = delete;
		PhysicsWorld& operator=(const PhysicsWorld&) = delete;

		const PhysicsSettings& getSettings() const;

		// Gövdeleri sahneyle eşitler (bkz. yukarı). Her adımdan önce.
		void syncBodies();
		// Tek bir fizik adımı (saniye).
		void step(float deltaTime);
		// Dinamik gövdelerin pozunu Transform'lara yazar; alpha (0..1) son iki adım arasındaki konum. Script nesneyi bu arada
		// taşıdıysa üzerine yazılmaz (bir sonraki adımda ışınlanır).
		void writeTransforms(float alpha);

		// Sabit adım biriktiricisi (SceneHost kullanır).
		float accumulator = 0.0f;

		size_t getBodyCount() const;
		size_t getActiveBodyCount() const;

		// RigidBody'nin script API'si (gövde kimliği RigidBody'nin bağlantısında).
		void addForce(uint32_t body, const Vector3& force, ForceMode mode, float mass);
		Vector3 getVelocity(uint32_t body) const;
		void setVelocity(uint32_t body, const Vector3& velocity);
		Vector3 getAngularVelocity(uint32_t body) const;		// derece/saniye
		void setAngularVelocity(uint32_t body, const Vector3& degreesPerSecond);

		// Uygulama kapanırken: Jolt'un iş parçacıkları (bütün dünyalar yok edildikten sonra).
		static void shutdownRuntime();
	private:
		// RigidBody'nin özel bağlantısı (gövde kimliği, bekleyen hızlar).
		static void setLink(RigidBody& body, PhysicsWorld* world, uint32_t id);
		static Detail::PhysicsBodyLink& getLink(RigidBody& body);

		struct Impl;
		std::unique_ptr<Impl> m_impl;
	};
}
