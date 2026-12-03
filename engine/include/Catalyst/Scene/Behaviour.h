#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/Timestep.h"

#include <memory>
#include <string>
#include <type_traits>
#include <typeinfo>

namespace Catalyst {
	struct Collision;

	// Oyun kodu (script) bundan türetilir. Bir entity'ye addComponent<T>() ile eklenir; motor
	// oyun çalışırken fonksiyonlarını kendisi çağırır. İstediğiniz kadar alan ekleyebilirsiniz.
	//
	//   class Rotator : public Behaviour {
	//   public:
	//       float speed = 90.0f;   // derece/saniye
	//       void onUpdate(Timestep ts) override { getTransform().rotate(Vector3::up, speed * ts); }
	//   };
	//
	// Sıra: onCreate (eklenince / oyun başlarken) -> onStart (ilk onUpdate'ten hemen önce) -> her fizik adımında
	// onFixedUpdate -> her frame onUpdate
	// -> onDestroy (Behaviour, entity'si ya da oyun durunca). Pasif entity'lerde ve devre dışı Behaviour'larda
	// onUpdate çağrılmaz. Sahne düzenlenirken (oyun çalışmıyorken) hiçbiri çağrılmaz.
	class CATALYST_API Behaviour {
	public:
		Behaviour() = default;
		Behaviour(const Behaviour&) = default;
		Behaviour& operator=(const Behaviour&) = default;
		virtual ~Behaviour() = default;

		// Nesne oyuna girince bir kez (oyun başında ya da oyun sırasında oluşunca); alanlar okunmuştur.
		virtual void onCreate() {}
		// İlk onUpdate'ten hemen önce bir kez (bütün onCreate'lerden sonra: diğer nesneler hazır).
		virtual void onStart() {}
		// Her frame. ts: bu frame'in süresi (saniye); hareketi frame hızından bağımsız yapmak için çarpın.
		virtual void onUpdate(Timestep /*ts*/) {}
		// Her fizik adımında bir kez, sabit aralıkla (saniyede 60; ts hep aynı). Sürekli kuvvetler
		// (RigidBody::addForce) burada uygulanır. Bir frame'de hiç ya da birden fazla kez çağrılabilir.
		virtual void onFixedUpdate(Timestep /*ts*/) {}

		// Fizik olayları. Fizik adımından sonra, iki nesnenin de Behaviour'larına gelir. Collision: iki
		// collider çarpıştı (en az birinde Dynamic RigidBody). Trigger: biri tetikleyici (isTrigger) ve diğeri içine girdi.
		// Enter ilk temas adımında, Stay temas sürdükçe her fizik adımında (uyuyan nesnelerde gelmez), Exit ayrılınca ya da
		// diğer nesne silinince / pasifleşince.
		virtual void onCollisionEnter(const Collision& /*collision*/) {}
		virtual void onCollisionStay(const Collision& /*collision*/) {}
		virtual void onCollisionExit(const Collision& /*collision*/) {}
		virtual void onTriggerEnter(Entity /*other*/) {}
		virtual void onTriggerStay(Entity /*other*/) {}
		virtual void onTriggerExit(Entity /*other*/) {}
		// Nesne silinince, Behaviour kaldırılınca ya da oyun durunca (onCreate'i çağrılmışsa).
		virtual void onDestroy() {}

		// Üzerinde bulunduğu entity ve onun bileşenleri.
		Entity getEntity() const { return m_entity; }
		Transform& getTransform() const { return m_entity.getTransform(); }
		Scene& getScene() const { return *m_entity.getScene(); }
		template<typename T>
		T* getComponent() const { return m_entity.getComponent<T>(); }
		template<typename T>
		T& addComponent() const { return m_entity.addComponent<T>(); }
		template<typename T>
		bool hasComponent() const { return m_entity.hasComponent<T>(); }

		// Devre dışı bir Behaviour'un onUpdate'i ve onFixedUpdate'i çağrılmaz (Inspector'daki "Etkin" kutusu).
		bool isEnabled() const { return m_enabled; }
		void setEnabled(bool enabled) { m_enabled = enabled; }
	private:
		friend class Entity;
		friend class Scene;
		friend class SceneHost;
		Entity m_entity;
		bool m_enabled = true;
	};

	namespace Detail {
		// Bir Behaviour tipini oluşturmak ve (sahne kopyalanırken) kopyalamak için motorun bilmesi gerekenler.
		// Kullanıcı bununla uğraşmaz: addComponent<T>() ilk çağrıldığında kendiliğinden üretilir.
		struct BehaviourType {
			std::string name;
			std::unique_ptr<Behaviour> (*create)() = nullptr;
			std::unique_ptr<Behaviour> (*clone)(const Behaviour& source) = nullptr;	// kopyalanamayan tiplerde nullptr döner
		};

		// "class Oyun::Rotator" -> "Oyun::Rotator"
		CATALYST_API std::string makeBehaviourTypeName(const char* compilerTypeName);
		CATALYST_API void registerBehaviourType(const BehaviourType& type);

		template<typename T>
		const BehaviourType& behaviourTypeOf() {
			static_assert(std::is_base_of_v<Behaviour, T>, "T, Behaviour'dan türemeli.");
			static_assert(std::is_default_constructible_v<T>, "Behaviour'ların parametresiz bir constructor'ı olmalı (alanlara varsayılan değer verin).");
			static const BehaviourType type{
				makeBehaviourTypeName(typeid(T).name()),
				[]() -> std::unique_ptr<Behaviour> { return std::make_unique<T>(); },
				[](const Behaviour& source) -> std::unique_ptr<Behaviour> {
					if constexpr (std::is_copy_constructible_v<T>)
						return std::make_unique<T>(static_cast<const T&>(source));
					else
						return nullptr;
				},
			};
			static const bool registered = (registerBehaviourType(type), true);
			(void)registered;
			return type;
		}
	}
}
