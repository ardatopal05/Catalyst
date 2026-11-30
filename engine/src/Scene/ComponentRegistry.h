#pragma once
#include "Core/Base.h"
#include "Scene/SceneData.h"

#include <span>
#include <string_view>

namespace Catalyst {
	// Bir bileşen tipi üzerinde tip bilmeden yapılabilen işlemler (roadmap 5.3). Kullanım yerleri: Entity'nin
	// addComponent/getComponent'i, sahne kopyalama ve Instantiate, ileride editördeki "Add Component" menüsü (Faz 7),
	// serialization (Faz 6) ve GameModule'den gelen bileşenler (Faz 8).
	struct ComponentType {
		std::string_view name;
		std::string_view category;
		Detail::ComponentId id = Detail::ComponentId::Count;
		bool removable = true;	// Transform kaldırılamaz
		bool (*has)(const entt::registry& registry, entt::entity entity) = nullptr;
		void* (*get)(entt::registry& registry, entt::entity entity) = nullptr;
		// Varsa var olanı döner.
		void* (*add)(entt::registry& registry, entt::entity entity) = nullptr;
		void (*remove)(entt::registry& registry, entt::entity entity) = nullptr;
		// from'daki bileşeni to'ya kopyalar (to'da varsa üzerine yazar).
		void (*copy)(const entt::registry& source, entt::entity from, entt::registry& destination, entt::entity to) = nullptr;
	};

	class CATALYST_API ComponentRegistry {
	public:
		// Motorun yerleşik bileşenleri (Transform, Camera, Light, MeshRenderer).
		static std::span<const ComponentType> getBuiltinTypes();
		static const ComponentType& get(Detail::ComponentId id);
		static const ComponentType* find(std::string_view name);
		// Kayıtlı Behaviour tipleri: oyun modülünün (GameModule) script'leri ve uygulamanın kendi içinde derlenenler
		// (sandbox, testler; addComponent ile ilk kullanıldığında ya da reflection kaydında kaydolur).
		static std::span<const Detail::BehaviourType* const> getBehaviourTypes();
		static const Detail::BehaviourType* findBehaviourType(std::string_view name);
		// Tipi kaydeden oyun modülü (Scripting::ModuleId; 0: uygulamanın kendisi).
		static uint64_t getBehaviourTypeOwner(const Detail::BehaviourType& type);
	};
}
