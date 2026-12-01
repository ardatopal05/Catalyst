#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Physics.h"
#include "Catalyst/Scene/RigidBody.h"
#include "Physics/PhysicsSettings.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Catalyst {
	class Scene;

	// Bir fizik adımında olan temas olayı (bir nesne çifti için bir kez; SceneHost iki tarafın Behaviour'larına iletir).
	// a ve b sahnedeki entity'lerin tanıtıcıları (entt::entity); silinmiş olabilirler (Exit).
	struct PhysicsEvent {
		enum class Type : uint8_t { CollisionEnter, CollisionStay, CollisionExit, TriggerEnter, TriggerStay, TriggerExit };
		Type type = Type::CollisionEnter;
		uint32_t a = 0, b = 0;
		Vector3 point;
		Vector3 normal;				// b'den a'ya
		Vector3 relativeVelocity;	// a'nın b'ye göre hızı
	};

	// Bir sahnenin fizik dünyası (roadmap 9.1; Jolt Physics). Sahne çalışırken (Play, Simulate) vardır; SceneHost kurar ve
	// adımlar. Sahnedeki RigidBody ve collider'ları (Box/Sphere/Capsule/Mesh) gövdelere eşler:
	//
	//   - collider'ı olup RigidBody'si olmayan nesne statik gövdedir; RigidBody'nin türü Static/Kinematic/Dynamic
	//   - bir nesnenin collider'ları tek şekildir (birden fazlaysa birleşik); boyutlar dünya ölçeğiyle çarpılır; trigger olan
	//     parçalar temasta çarpışmaz (yalnızca olay), hepsi trigger ise gövde sensördür
	//   - nesnenin katmanı (Entity::getLayer) gövdenin katmanıdır; çarpışma matrisi PhysicsSettings'te
	//   - bileşen eklenir, silinir, değişir ya da nesne pasifleşirse gövde bir sonraki adımda yeniden kurulur
	//   - script'in taşıdığı nesne ışınlanır; kinematik gövde Transform'unu hedef alarak hareket eder (çarptığını iter)
	//   - dinamik gövdelerin pozu adımlardan sonra Transform'a yazılır, iki adım arasında yumuşatılarak (interpolasyon)
	//   - temaslar adımdan sonra olaylara çevrilir (takeEvents): uykuya dalan nesneler temasını kaybetmiş sayılmaz
	//
	// Jolt türleri yalnızca kaynak dosyasında; motorun geri kalanı Jolt görmez.
	class CATALYST_API PhysicsWorld {
	public:
		explicit PhysicsWorld(Scene& scene, const PhysicsSettings& settings = PhysicsSettings::getProject());
		~PhysicsWorld();
		PhysicsWorld(const PhysicsWorld&) = delete;
		PhysicsWorld& operator=(const PhysicsWorld&) = delete;

		const PhysicsSettings& getSettings() const;

		// Gövdeleri sahneyle eşitler (bkz. yukarı). Her adımdan önce.
		void syncBodies();
		// Tek bir fizik adımı (saniye); sonra temas olayları hazırlanır.
		void step(float deltaTime);
		// Son adımların temas olayları (alınınca boşalır).
		std::vector<PhysicsEvent> takeEvents();
		// Dinamik gövdelerin pozunu Transform'lara yazar; alpha (0..1) son iki adım arasındaki konum. Script nesneyi bu arada
		// taşıdıysa üzerine yazılmaz (bir sonraki adımda ışınlanır).
		void writeTransforms(float alpha);

		// Sabit adım biriktiricisi (SceneHost kullanır).
		float accumulator = 0.0f;

		size_t getBodyCount() const;
		size_t getActiveBodyCount() const;
		// Gövdesi kurulamayan (ör. mesh'i yüklenmeyi bekleyen) nesne sayısı: bir sonraki eşitlemede yeniden denenir.
		size_t getPendingBodyCount() const;

		Vector3 getGravity() const;
		void setGravity(const Vector3& gravity);

		// Sorgular (Physics:: kullanıcı API'si bunları çağırır). direction'ın boyu önemsiz.
		bool raycast(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers, RaycastHit* hit) const;
		std::vector<RaycastHit> raycastAll(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers) const;
		bool sphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers,
			RaycastHit* hit) const;
		bool boxCast(const Vector3& center, const Vector3& size, const Quaternion& rotation, const Vector3& direction, float maxDistance,
			LayerMask layers, bool hitTriggers, RaycastHit* hit) const;
		std::vector<Entity> overlapSphere(const Vector3& center, float radius, LayerMask layers, bool hitTriggers) const;
		std::vector<Entity> overlapBox(const Vector3& center, const Vector3& size, const Quaternion& rotation, LayerMask layers, bool hitTriggers) const;

		// RigidBody'nin script API'si (gövde kimliği RigidBody'nin bağlantısında).
		void addForce(uint32_t body, const Vector3& force, ForceMode mode, float mass);
		Vector3 getVelocity(uint32_t body) const;
		void setVelocity(uint32_t body, const Vector3& velocity);
		Vector3 getAngularVelocity(uint32_t body) const;		// derece/saniye
		void setAngularVelocity(uint32_t body, const Vector3& degreesPerSecond);

		// Physics:: sorgularının kullandığı dünya: o an güncellenen sahneninki (SceneHost kapsamla kurar).
		static PhysicsWorld* getCurrent();
		class CATALYST_API CurrentScope {
		public:
			explicit CurrentScope(PhysicsWorld* world);
			~CurrentScope();
			CurrentScope(const CurrentScope&) = delete;
			CurrentScope& operator=(const CurrentScope&) = delete;
		private:
			PhysicsWorld* m_previous;
		};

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
