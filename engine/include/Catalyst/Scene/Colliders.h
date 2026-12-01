#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"

namespace Catalyst {
	// Fizik şekilleri (Unity'deki Collider'lar). Boyutlar nesnenin kendi eksenlerinde ve Transform'un ölçeğiyle çarpılır;
	// center nesnenin merkezine göre kaydırmadır. RigidBody'si olmayan nesnenin collider'ı statiktir (zemin, duvar). Bir nesnede
	// birden fazla collider olabilir (hepsi birlikte tek şekil).
	//
	// isTrigger: çarpışmaz, yalnızca içine girildiğini bildirir (Behaviour::onTriggerEnter; toplanabilir nesne, kapı
	// tetikleyicisi). Bir nesnede trigger olan ve olmayan collider'lar birlikte olabilir.

	struct BoxCollider {
		Vector3 size = Vector3::one;	// kenar uzunlukları (birim)
		Vector3 center = Vector3::zero;
		bool isTrigger = false;
	};

	struct SphereCollider {
		float radius = 0.5f;			// ölçeğin en büyük ekseniyle çarpılır
		Vector3 center = Vector3::zero;
		bool isTrigger = false;
	};

	// Y ekseni boyunca hap: karakterler için. height uçlar dahil toplam boydur (en az 2 x radius).
	struct CapsuleCollider {
		float radius = 0.5f;
		float height = 2.0f;
		Vector3 center = Vector3::zero;
		bool isTrigger = false;
	};

	// Bir mesh'in şekli (Unity: MeshCollider). mesh boşsa nesnenin MeshRenderer'ındaki mesh. Düz (convex = false) mesh
	// collider yalnızca hareket etmeyen ya da Kinematic nesnelerde olur (zemin, bina, arazi); Dynamic bir RigidBody ile
	// convex kullanılır (verilmezse otomatik, uyarıyla). convex: mesh'i saran dışbükey şekil (en çok 256 köşe; hızlı).
	struct MeshCollider {
		Mesh mesh;
		bool convex = false;
		bool isTrigger = false;
	};

	template<>
	struct Detail::ComponentIdOf<BoxCollider> {
		static constexpr ComponentId value = ComponentId::BoxCollider;
	};

	template<>
	struct Detail::ComponentIdOf<SphereCollider> {
		static constexpr ComponentId value = ComponentId::SphereCollider;
	};

	template<>
	struct Detail::ComponentIdOf<CapsuleCollider> {
		static constexpr ComponentId value = ComponentId::CapsuleCollider;
	};

	template<>
	struct Detail::ComponentIdOf<MeshCollider> {
		static constexpr ComponentId value = ComponentId::MeshCollider;
	};
}
