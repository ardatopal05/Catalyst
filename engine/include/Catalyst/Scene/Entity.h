#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/UUID.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Catalyst {
	class Behaviour;
	class Scene;
	class Transform;

	namespace Detail {
		struct BehaviourType;
		template<typename T>
		const BehaviourType& behaviourTypeOf();

		// Motorun yerleşik bileşenleri.
		enum class ComponentId : uint32_t {
			Transform, Camera, Light, MeshRenderer, RigidBody, BoxCollider, SphereCollider, CapsuleCollider, MeshCollider,
			AudioSource, AudioListener, SkinnedMeshRenderer, Animator, Canvas, RectTransform, UIImage, UIText, UIButton, Count
		};

		// Her yerleşik bileşenin kendi başlığında özelleştirilir.
		template<typename T>
		struct ComponentIdOf {
			static_assert(sizeof(T) == 0, "Bu tip bir bileşen değil: yerleşik bir bileşen (Transform, Camera, Light, MeshRenderer, RigidBody, "
				"BoxCollider, SphereCollider, CapsuleCollider, MeshCollider, AudioSource, AudioListener, SkinnedMeshRenderer, Animator, Canvas, "
				"RectTransform, UIImage, UIText, UIButton) "
				"ya da Behaviour'dan türeyen bir sınıf olmalı.");
		};
	}

	// Sahnedeki bir nesne. Bileşenler taşır: her entity'de bir Transform vardır, diğerleri
	// (Camera, Light, MeshRenderer, kendi Behaviour'larınız) addComponent ile eklenir.
	// Entity küçük bir tanıtıcıdır: kopyalamak ucuzdur, kopyalar aynı nesneyi gösterir.
	//
	//   Entity lamp = scene.createEntity("Lamba");
	//   lamp.getTransform().position = { 0.0f, 3.0f, 0.0f };
	//   lamp.addComponent<Light>().color = Color::orange;
	//   lamp.addComponent<Flicker>();                  // kendi Behaviour'unuz
	//   if (Light* light = lamp.getComponent<Light>()) light->intensity = 2.0f;
	class CATALYST_API Entity {
	public:
		Entity() = default;

		// Silinmiş ya da hiç oluşturulmamış entity'ler için false.
		bool isValid() const;
		explicit operator bool() const { return isValid(); }

		const std::string& getName() const;
		void setName(std::string_view name) const;
		const std::string& getTag() const;
		void setTag(std::string_view tag) const;
		// Katman (0..31). Fizikte hangi nesnelerin çarpıştığını ve sorguların neyi gördüğünü belirler
		// (bkz. LayerMask). Ad için LayerMask::nameToLayer("Player").
		int getLayer() const;
		void setLayer(int layer) const;
		// Kalıcı kimlik: sahne kopyalansa da kaydedilip açılsa da aynı kalır.
		UUID getID() const;

		// Pasif bir entity (ve çocukları) güncellenmez, çizilmez ve fizikte yer almaz. isActive: kendi kutusu.
		bool isActive() const;
		void setActive(bool active) const;
		// Kendisi ve bütün parent'ları aktif mi (gerçekten oyunda mı).
		bool isActiveInHierarchy() const;

		Transform& getTransform() const;

		// T: yerleşik bir bileşen (Camera, Light, MeshRenderer) ya da bir Behaviour. Yerleşik bileşen zaten varsa
		// var olan döner; Behaviour'lardan bir entity'de birden fazla olabilir.
		template<typename T>
		T& addComponent() const;
		// Yoksa nullptr (Behaviour'larda T'den türeyenler de bulunur).
		template<typename T>
		T* getComponent() const;
		template<typename T>
		bool hasComponent() const { return getComponent<T>() != nullptr; }
		template<typename T>
		void removeComponent() const;

		// Hiyerarşi: parent dönünce/hareket edince çocukları da onunla birlikte döner/hareket eder.
		Entity getParent() const;
		// Geçersiz bir parent, entity'yi kök yapar. keepWorldTransform: dünyadaki konumu, dönüşü ve ölçeği korunur
		// (yeri değişmez); false ise yerel değerler aynı kalır, yeni parent'a göre yorumlanır.
		void setParent(Entity parent, bool keepWorldTransform = true) const;
		size_t getChildCount() const;
		Entity getChild(size_t index) const;
		std::vector<Entity> getChildren() const;
		// Bu ismi taşıyan ilk doğrudan çocuk (yoksa geçersiz entity).
		Entity findChild(std::string_view name) const;

		Scene* getScene() const { return m_scene; }

		bool operator==(const Entity& other) const = default;
	private:
		friend class Scene;
		friend class SceneHost;
		friend class Transform;
		static constexpr uint32_t NullHandle = 0xFFFFFFFFu;

		Entity(Scene* scene, uint32_t handle) : m_scene(scene), m_handle(handle) {}

		void* addBuiltin(Detail::ComponentId id) const;
		void* getBuiltin(Detail::ComponentId id) const;
		void removeBuiltin(Detail::ComponentId id) const;
		Behaviour& addBehaviour(const Detail::BehaviourType& type) const;
		size_t getBehaviourCount() const;
		Behaviour* getBehaviour(size_t index) const;
		void removeBehaviour(Behaviour& behaviour) const;

		Scene* m_scene = nullptr;
		uint32_t m_handle = NullHandle;
	};

	template<typename T>
	T& Entity::addComponent() const {
		if constexpr (std::is_base_of_v<Behaviour, T>)
			return static_cast<T&>(addBehaviour(Detail::behaviourTypeOf<T>()));
		else
			return *static_cast<T*>(addBuiltin(Detail::ComponentIdOf<T>::value));
	}

	template<typename T>
	T* Entity::getComponent() const {
		if constexpr (std::is_base_of_v<Behaviour, T>) {
			for (size_t i = 0, count = getBehaviourCount(); i < count; ++i) {
				if (T* behaviour = dynamic_cast<T*>(getBehaviour(i)))
					return behaviour;
			}
			return nullptr;
		}
		else {
			return static_cast<T*>(getBuiltin(Detail::ComponentIdOf<T>::value));
		}
	}

	template<typename T>
	void Entity::removeComponent() const {
		if constexpr (std::is_base_of_v<Behaviour, T>) {
			if (T* behaviour = getComponent<T>())
				removeBehaviour(*behaviour);
		}
		else {
			removeBuiltin(Detail::ComponentIdOf<T>::value);
		}
	}
}
