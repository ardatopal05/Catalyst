#include "Scene/ComponentRegistry.h"
#include "Core/Assert.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <string>
#include <vector>

using namespace Catalyst;

namespace {
	template<typename T>
	ComponentType makeType(std::string_view name, std::string_view category, bool removable = true) {
		ComponentType type;
		type.name = name;
		type.category = category;
		type.id = Detail::ComponentIdOf<T>::value;
		type.removable = removable;
		type.has = [](const entt::registry& registry, entt::entity entity) { return registry.all_of<T>(entity); };
		type.get = [](entt::registry& registry, entt::entity entity) -> void* { return registry.try_get<T>(entity); };
		type.add = [](entt::registry& registry, entt::entity entity) -> void* { return &registry.get_or_emplace<T>(entity); };
		type.remove = [](entt::registry& registry, entt::entity entity) { registry.remove<T>(entity); };
		type.copy = [](const entt::registry& source, entt::entity from, entt::registry& destination, entt::entity to) {
			destination.emplace_or_replace<T>(to, source.get<T>(from));
		};
		return type;
	}

	const std::array<ComponentType, static_cast<size_t>(Detail::ComponentId::Count)>& builtinTypes() {
		static const auto types = [] {
			std::array<ComponentType, static_cast<size_t>(Detail::ComponentId::Count)> result;
			ComponentType transform = makeType<Transform>("Transform", "Temel", false);
			// Transform her entity'de vardır (sahne oluşturur): yalnızca değerleri kopyalanır, kime ait olduğu değişmez.
			transform.add = [](entt::registry& registry, entt::entity entity) -> void* { return registry.try_get<Transform>(entity); };
			transform.remove = [](entt::registry&, entt::entity) {};
			transform.copy = [](const entt::registry& source, entt::entity from, entt::registry& destination, entt::entity to) {
				destination.get<Transform>(to) = source.get<Transform>(from);
			};
			result[static_cast<size_t>(Detail::ComponentId::Transform)] = transform;
			result[static_cast<size_t>(Detail::ComponentId::Camera)] = makeType<Camera>("Camera", "Render");
			result[static_cast<size_t>(Detail::ComponentId::Light)] = makeType<Light>("Light", "Render");
			result[static_cast<size_t>(Detail::ComponentId::MeshRenderer)] = makeType<MeshRenderer>("MeshRenderer", "Render");
			return result;
		}();
		return types;
	}

	struct BehaviourTypeList {
		std::mutex mutex;
		std::vector<const Detail::BehaviourType*> types;
	};

	BehaviourTypeList& behaviourTypes() {
		static BehaviourTypeList list;
		return list;
	}
}

std::span<const ComponentType> ComponentRegistry::getBuiltinTypes() {
	return builtinTypes();
}

const ComponentType& ComponentRegistry::get(Detail::ComponentId id) {
	CATALYST_CORE_ASSERT(id < Detail::ComponentId::Count, "Geçersiz bileşen kimliği {0}", static_cast<uint32_t>(id));
	return builtinTypes()[static_cast<size_t>(id)];
}

const ComponentType* ComponentRegistry::find(std::string_view name) {
	for (const ComponentType& type : builtinTypes()) {
		if (type.name == name)
			return &type;
	}
	return nullptr;
}

std::span<const Detail::BehaviourType* const> ComponentRegistry::getBehaviourTypes() {
	// Kayıtlar yalnızca eklenir (silinmez); dönen görünüm bir sonraki kayda kadar geçerlidir.
	return behaviourTypes().types;
}

const Detail::BehaviourType* ComponentRegistry::findBehaviourType(std::string_view name) {
	BehaviourTypeList& list = behaviourTypes();
	std::lock_guard lock(list.mutex);
	for (const Detail::BehaviourType* type : list.types) {
		if (type->name == name)
			return type;
	}
	return nullptr;
}

// --- Behaviour tipleri (Catalyst/Scene/Behaviour.h) ---

std::string Detail::makeBehaviourTypeName(const char* compilerTypeName) {
	// MSVC: "class Rotator", "struct Oyun::Kapi", "class Tur<class Ic>"
	std::string name = compilerTypeName ? compilerTypeName : "";
	for (std::string_view prefix : { std::string_view("class "), std::string_view("struct ") }) {
		for (size_t position = name.find(prefix); position != std::string::npos; position = name.find(prefix, position))
			name.erase(position, prefix.size());
	}
	return name;
}

void Detail::registerBehaviourType(const BehaviourType& type) {
	BehaviourTypeList& list = behaviourTypes();
	std::lock_guard lock(list.mutex);
	if (std::find(list.types.begin(), list.types.end(), &type) == list.types.end())
		list.types.push_back(&type);
}
