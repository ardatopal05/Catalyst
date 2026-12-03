#include "Scene/ComponentRegistry.h"
#include "Core/Assert.h"
#include "Core/Log/EngineLog.h"
#include "Scripting/ScriptRegistry.h"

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
			result[static_cast<size_t>(Detail::ComponentId::RigidBody)] = makeType<RigidBody>("RigidBody", "Fizik");
			result[static_cast<size_t>(Detail::ComponentId::BoxCollider)] = makeType<BoxCollider>("BoxCollider", "Fizik");
			result[static_cast<size_t>(Detail::ComponentId::SphereCollider)] = makeType<SphereCollider>("SphereCollider", "Fizik");
			result[static_cast<size_t>(Detail::ComponentId::CapsuleCollider)] = makeType<CapsuleCollider>("CapsuleCollider", "Fizik");
			result[static_cast<size_t>(Detail::ComponentId::MeshCollider)] = makeType<MeshCollider>("MeshCollider", "Fizik");
			result[static_cast<size_t>(Detail::ComponentId::AudioSource)] = makeType<AudioSource>("AudioSource", "Ses");
			result[static_cast<size_t>(Detail::ComponentId::AudioListener)] = makeType<AudioListener>("AudioListener", "Ses");
			result[static_cast<size_t>(Detail::ComponentId::SkinnedMeshRenderer)] = makeType<SkinnedMeshRenderer>("SkinnedMeshRenderer", "Render");
			result[static_cast<size_t>(Detail::ComponentId::Animator)] = makeType<Animator>("Animator", "Animasyon");
			result[static_cast<size_t>(Detail::ComponentId::Canvas)] = makeType<Canvas>("Canvas", "UI");
			result[static_cast<size_t>(Detail::ComponentId::RectTransform)] = makeType<RectTransform>("RectTransform", "UI");
			result[static_cast<size_t>(Detail::ComponentId::UIImage)] = makeType<UIImage>("UIImage", "UI");
			result[static_cast<size_t>(Detail::ComponentId::UIText)] = makeType<UIText>("UIText", "UI");
			result[static_cast<size_t>(Detail::ComponentId::UIButton)] = makeType<UIButton>("UIButton", "UI");
			return result;
		}();
		return types;
	}

	struct BehaviourTypeList {
		std::mutex mutex;
		std::vector<const Detail::BehaviourType*> types;
		std::vector<Scripting::ModuleId> owners;	// types ile aynı sırada; 0: uygulamanın kendisi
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
	// Dönen görünüm bir sonraki kayda ya da oyun modülünün boşaltılmasına kadar geçerlidir.
	return behaviourTypes().types;
}

Scripting::ModuleId ComponentRegistry::getBehaviourTypeOwner(const Detail::BehaviourType& type) {
	BehaviourTypeList& list = behaviourTypes();
	std::lock_guard lock(list.mutex);
	const auto it = std::find(list.types.begin(), list.types.end(), &type);
	return it != list.types.end() ? list.owners[static_cast<size_t>(it - list.types.begin())] : 0;
}

size_t Scripting::Internal::unregisterBehaviourTypes(ModuleId id) {
	BehaviourTypeList& list = behaviourTypes();
	std::lock_guard lock(list.mutex);
	size_t removed = 0;
	for (size_t i = list.types.size(); i-- > 0;) {
		if (list.owners[i] != id)
			continue;
		list.types.erase(list.types.begin() + static_cast<std::ptrdiff_t>(i));
		list.owners.erase(list.owners.begin() + static_cast<std::ptrdiff_t>(i));
		++removed;
	}
	return removed;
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
	// Sahibi: yüklenmekte olan oyun modülü ya da (kayıt sonradan, oyun kodu bir Behaviour'u ilk kez eklerken yapıldıysa)
	// tipin kodunun bulunduğu modül.
	Scripting::ModuleId owner = Scripting::getRegisteringModule();
	if (owner == 0)
		owner = Scripting::findModuleOfAddress(reinterpret_cast<const void*>(type.create));
	BehaviourTypeList& list = behaviourTypes();
	std::lock_guard lock(list.mutex);
	if (std::find(list.types.begin(), list.types.end(), &type) != list.types.end())
		return;
	// Motorun bileşenleriyle ya da başka bir modülün Behaviour'uyla aynı ad: sahne dosyasındaki tip adı belirsiz kalır.
	const bool builtinName = std::any_of(builtinTypes().begin(), builtinTypes().end(), [&](const ComponentType& builtin) { return builtin.name == type.name; });
	const auto sameName = std::find_if(list.types.begin(), list.types.end(), [&](const BehaviourType* existing) { return existing->name == type.name; });
	if (builtinName || (sameName != list.types.end() && list.owners[static_cast<size_t>(sameName - list.types.begin())] != owner)) {
		CATALYST_CORE_ERROR("Script '{0}' kaydedilemedi: bu ad motorun bir bileşeninde ya da başka bir modülde kullanılıyor; yeniden adlandırın.", type.name);
		return;
	}
	if (sameName != list.types.end()) {
		// Aynı modülden aynı adla ikinci bir tip nesnesi: yenisi geçerli.
		const size_t index = static_cast<size_t>(sameName - list.types.begin());
		list.types[index] = &type;
		return;
	}
	list.types.push_back(&type);
	list.owners.push_back(owner);
}
