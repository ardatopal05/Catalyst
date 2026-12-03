#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>

namespace Catalyst {
	class PhysicsWorld;

	enum class BodyType : uint8_t {
		Static,		// hiç hareket etmez (zemin, duvar). Collider'ı olup RigidBody'si olmayan nesne de statiktir.
		Kinematic,	// fizik onu itmez; Transform'unu siz (script) hareket ettirirsiniz, o diğerlerini iter (asansör, kapı)
		Dynamic,	// kütlesi var: yerçekimi ve çarpışmalar hareket ettirir
	};

	// addForce'a verilen değerin nasıl yorumlanacağı.
	enum class ForceMode : uint8_t {
		Force,			// kuvvet (Newton), kütleye bölünür; her fizik adımında sürekli uygulanmalı (onFixedUpdate)
		Acceleration,	// ivme (m/s²), kütleden bağımsız
		Impulse,		// anlık itme (N·s), kütleye bölünür (zıplama, patlama)
		VelocityChange,	// anlık hız değişimi (m/s), kütleden bağımsız
	};

	namespace Detail {
		// Fizik dünyasındaki gövdeye bağlantı (motor kurar). Kopyalanmaz: kopya (Play, instantiate) kendi gövdesini alır.
		// Gövde henüz yokken (ör. bileşen bu frame eklendi) verilen hız ve itmeler saklanır, gövde oluşunca uygulanır.
		struct PhysicsBodyLink {
			PhysicsWorld* world = nullptr;
			uint32_t body = UINT32_MAX;
			Vector3 pendingVelocity;
			Vector3 pendingAngularVelocity;	// derece/saniye
			Vector3 pendingVelocityChange;	// itmeler ve hız değişimleri, kütleye bölünmüş
			bool hasPendingVelocity = false;
			bool hasPendingAngularVelocity = false;

			PhysicsBodyLink() = default;
			PhysicsBodyLink(const PhysicsBodyLink&) {}
			PhysicsBodyLink& operator=(const PhysicsBodyLink&) { return *this; }
		};
	}

	// Nesneyi fiziğe bırakır: yerçekimiyle düşer, çarpışır, itilir. Şekli aynı nesnedeki collider'lardır (BoxCollider,
	// SphereCollider, CapsuleCollider); collider'ı yoksa çarpışmaz ama düşer. Fizik yalnızca Play'de (ve editörde Simulate'te)
	// çalışır, sabit adımlarla (saniyede 60); Transform adımlar arasında yumuşatılır.
	//
	//   RigidBody* body = getComponent<RigidBody>();
	//   if (Input::isActionDown("Jump")) body->addForce(Vector3::up * 5.0f, ForceMode::Impulse);
	//
	// Sürekli kuvvetler onFixedUpdate'te uygulanır (her fizik adımında bir kez).
	struct RigidBody {
		BodyType type = BodyType::Dynamic;
		float mass = 1.0f;				// kg
		float friction = 0.5f;			// 0: buz, 1: lastik
		float bounciness = 0.0f;		// 0: sekmez, 1: hiç enerji kaybetmeden seker
		float linearDamping = 0.05f;	// hava direnci gibi yavaşlama
		float angularDamping = 0.05f;
		bool useGravity = true;
		// Bu eksen etrafında dönmesin (ör. devrilmeyen bir karakter için X ve Z).
		bool freezeRotationX = false;
		bool freezeRotationY = false;
		bool freezeRotationZ = false;

		CATALYST_API void addForce(const Vector3& force, ForceMode mode = ForceMode::Force);
		// Hız (m/s) ve açısal hız (derece/saniye), dünya eksenlerinde.
		CATALYST_API Vector3 getVelocity() const;
		CATALYST_API void setVelocity(const Vector3& velocity);
		CATALYST_API Vector3 getAngularVelocity() const;
		CATALYST_API void setAngularVelocity(const Vector3& degreesPerSecond);
	private:
		friend class PhysicsWorld;
		Detail::PhysicsBodyLink m_link;
	};

	template<>
	struct Detail::ComponentIdOf<RigidBody> {
		static constexpr ComponentId value = ComponentId::RigidBody;
	};
}
