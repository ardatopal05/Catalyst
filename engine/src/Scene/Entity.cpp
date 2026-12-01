#include "Catalyst/Scene/Entity.h"
#include "Catalyst/Physics.h"
#include "Core/Log/EngineLog.h"
#include "Math/MathInterop.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

#include <algorithm>

using namespace Catalyst;

namespace {
	// Geçersiz bir entity üzerinde çağrılan fonksiyonlar çökmez: hata log'lanır, varsayılan değer döner
	// (kullanıcı kodunun hatası; bkz. conventions.md §7).
	const std::string s_emptyString;
	Transform s_detachedTransform;

	void reportInvalid(const char* function) {
		CATALYST_CORE_ERROR("Entity::{0}: entity geçersiz (silinmiş ya da hiç oluşturulmamış).", function);
	}
}

#define CATALYST_ENTITY_DATA(function, fallback) \
	if (!isValid()) { reportInvalid(function); return fallback; } \
	SceneData& data = SceneHost::getData(*m_scene); \
	const entt::entity handle = static_cast<entt::entity>(m_handle)

bool Entity::isValid() const {
	return m_scene && m_handle != NullHandle && SceneHost::getRegistry(*m_scene).valid(static_cast<entt::entity>(m_handle));
}

const std::string& Entity::getName() const {
	CATALYST_ENTITY_DATA("getName", s_emptyString);
	return data.registry.get<NameComponent>(handle).name;
}

void Entity::setName(std::string_view name) const {
	CATALYST_ENTITY_DATA("setName", );
	data.registry.get<NameComponent>(handle).name = name;
}

const std::string& Entity::getTag() const {
	CATALYST_ENTITY_DATA("getTag", s_emptyString);
	return data.registry.get<NameComponent>(handle).tag;
}

void Entity::setTag(std::string_view tag) const {
	CATALYST_ENTITY_DATA("setTag", );
	data.registry.get<NameComponent>(handle).tag = tag;
}

int Entity::getLayer() const {
	CATALYST_ENTITY_DATA("getLayer", 0);
	return data.registry.get<NameComponent>(handle).layer;
}

void Entity::setLayer(int layer) const {
	CATALYST_ENTITY_DATA("setLayer", );
	if (layer < 0 || layer >= LayerMask::Count) {
		CATALYST_CORE_WARN("setLayer: katman 0..{0} olmalı ({1} verildi); değişmedi.", LayerMask::Count - 1, layer);
		return;
	}
	data.registry.get<NameComponent>(handle).layer = static_cast<uint8_t>(layer);
}

UUID Entity::getID() const {
	CATALYST_ENTITY_DATA("getID", UUID::invalid());
	return data.registry.get<IDComponent>(handle).id;
}

bool Entity::isActive() const {
	CATALYST_ENTITY_DATA("isActive", false);
	return data.registry.get<NameComponent>(handle).active;
}

void Entity::setActive(bool active) const {
	CATALYST_ENTITY_DATA("setActive", );
	data.registry.get<NameComponent>(handle).active = active;
	++data.hierarchyVersion;
}

bool Entity::isActiveInHierarchy() const {
	CATALYST_ENTITY_DATA("isActiveInHierarchy", false);
	return Catalyst::isActiveInHierarchy(data.registry, handle);
}

Transform& Entity::getTransform() const {
	CATALYST_ENTITY_DATA("getTransform", s_detachedTransform);
	return data.registry.get<Transform>(handle);
}

Entity Entity::getParent() const {
	CATALYST_ENTITY_DATA("getParent", Entity());
	const entt::entity parent = data.registry.get<RelationshipComponent>(handle).parent;
	return parent != entt::null ? Entity(m_scene, static_cast<uint32_t>(parent)) : Entity();
}

void Entity::setParent(Entity parent, bool keepWorldTransform) const {
	CATALYST_ENTITY_DATA("setParent", );
	entt::registry& registry = data.registry;
	entt::entity parentHandle = entt::null;
	if (parent.isValid()) {
		if (parent.m_scene != m_scene) {
			CATALYST_CORE_ERROR("Entity::setParent: '{0}' ile '{1}' farklı sahnelerde.", getName(), parent.getName());
			return;
		}
		parentHandle = static_cast<entt::entity>(parent.m_handle);
		if (parentHandle == handle || isDescendantOf(registry, parentHandle, handle)) {
			CATALYST_CORE_ERROR("Entity::setParent: '{0}', kendisinin ya da bir çocuğunun çocuğu yapılamaz.", getName());
			return;
		}
	}
	if (registry.get<RelationshipComponent>(handle).parent == parentHandle)
		return;

	// Dünyadaki dönüşüm korunacaksa: yeni yerel = inverse(yeni parent'ın dünyası) * eski dünya.
	const glm::mat4 world = computeWorldMatrix(registry, handle);
	detachFromParent(data, handle);
	attachToParent(data, handle, parentHandle);
	if (keepWorldTransform) {
		const glm::mat4 parentWorld = parentHandle != entt::null ? computeWorldMatrix(registry, parentHandle) : glm::mat4(1.0f);
		Transform& transform = registry.get<Transform>(handle);
		transform = Transform::fromMatrix(fromGlm(glm::inverse(parentWorld) * world));
	}
	// Önbellekteki dünya matrisi artık eski parent'a göre: bir sonraki güncellemede yeniden hesaplansın.
	registry.get<WorldTransformComponent>(handle).initialized = false;
}

size_t Entity::getChildCount() const {
	CATALYST_ENTITY_DATA("getChildCount", 0);
	return data.registry.get<RelationshipComponent>(handle).childCount;
}

Entity Entity::getChild(size_t index) const {
	CATALYST_ENTITY_DATA("getChild", Entity());
	size_t i = 0;
	for (entt::entity child = data.registry.get<RelationshipComponent>(handle).firstChild; child != entt::null;
		child = data.registry.get<RelationshipComponent>(child).nextSibling, ++i) {
		if (i == index)
			return Entity(m_scene, static_cast<uint32_t>(child));
	}
	return {};
}

std::vector<Entity> Entity::getChildren() const {
	CATALYST_ENTITY_DATA("getChildren", {});
	std::vector<Entity> children;
	for (entt::entity child = data.registry.get<RelationshipComponent>(handle).firstChild; child != entt::null;
		child = data.registry.get<RelationshipComponent>(child).nextSibling) {
		children.push_back(Entity(m_scene, static_cast<uint32_t>(child)));
	}
	return children;
}

Entity Entity::findChild(std::string_view name) const {
	CATALYST_ENTITY_DATA("findChild", Entity());
	for (entt::entity child = data.registry.get<RelationshipComponent>(handle).firstChild; child != entt::null;
		child = data.registry.get<RelationshipComponent>(child).nextSibling) {
		if (data.registry.get<NameComponent>(child).name == name)
			return Entity(m_scene, static_cast<uint32_t>(child));
	}
	return {};
}

// --- Bileşenler ---

void* Entity::addBuiltin(Detail::ComponentId id) const {
	CATALYST_ENTITY_DATA("addComponent", nullptr);
	return ComponentRegistry::get(id).add(data.registry, handle);
}

void* Entity::getBuiltin(Detail::ComponentId id) const {
	CATALYST_ENTITY_DATA("getComponent", nullptr);
	return ComponentRegistry::get(id).get(data.registry, handle);
}

void Entity::removeBuiltin(Detail::ComponentId id) const {
	CATALYST_ENTITY_DATA("removeComponent", );
	const ComponentType& type = ComponentRegistry::get(id);
	if (!type.removable) {
		CATALYST_CORE_ERROR("Entity::removeComponent: {0} kaldırılamaz ('{1}').", type.name, getName());
		return;
	}
	type.remove(data.registry, handle);
}

Behaviour& Entity::addBehaviour(const Detail::BehaviourType& type) const {
	// Geçersiz entity'ye eklenen Behaviour hiçbir sahneye ait olmaz ve hiç çağrılmaz; yine de geçerli bir nesne döner.
	static std::vector<std::unique_ptr<Behaviour>> s_orphans;
	if (!isValid()) {
		reportInvalid("addComponent");
		s_orphans.push_back(type.create());
		return *s_orphans.back();
	}
	SceneData& data = SceneHost::getData(*m_scene);
	const entt::entity handle = static_cast<entt::entity>(m_handle);

	std::unique_ptr<Behaviour> instance = type.create();
	Behaviour& behaviour = *instance;
	behaviour.m_entity = *this;
	ScriptComponent& scripts = data.registry.get_or_emplace<ScriptComponent>(handle);
	scripts.scripts.push_back({ std::move(instance), &type });
	// Oyun çalışırken eklenen Behaviour hemen oluşturulur (Unity'deki Awake); onStart bir sonraki güncellemede. Metinden
	// kurulurken (loadDepth) alanlar henüz okunmadı: onCreate'i kuran çağırır.
	if (data.running && data.loadDepth == 0) {
		scripts.scripts.back().created = true;
		++data.deferDepth;
		behaviour.onCreate();
		--data.deferDepth;
		if (data.deferDepth == 0)
			SceneHost::processPending(data);
	}
	return behaviour;
}

size_t Entity::getBehaviourCount() const {
	if (!isValid())
		return 0;
	const ScriptComponent* scripts = SceneHost::getRegistry(*m_scene).try_get<ScriptComponent>(static_cast<entt::entity>(m_handle));
	return scripts ? scripts->scripts.size() : 0;
}

Behaviour* Entity::getBehaviour(size_t index) const {
	if (!isValid())
		return nullptr;
	const ScriptComponent* scripts = SceneHost::getRegistry(*m_scene).try_get<ScriptComponent>(static_cast<entt::entity>(m_handle));
	if (!scripts || index >= scripts->scripts.size() || scripts->scripts[index].pendingRemoval)
		return nullptr;
	return scripts->scripts[index].behaviour.get();
}

void Entity::removeBehaviour(Behaviour& behaviour) const {
	CATALYST_ENTITY_DATA("removeComponent", );
	ScriptComponent* scripts = data.registry.try_get<ScriptComponent>(handle);
	if (!scripts)
		return;
	const auto it = std::find_if(scripts->scripts.begin(), scripts->scripts.end(),
		[&](const ScriptInstance& instance) { return instance.behaviour.get() == &behaviour; });
	if (it == scripts->scripts.end() || it->pendingRemoval)
		return;
	// Kaldırma her zaman frame sonuna (ya da hemen, script'ler çalışmıyorsa) ertelenir: Behaviour kendini kaldırıyor olabilir.
	it->pendingRemoval = true;
	data.pendingBehaviourRemovals.push_back(handle);
	if (data.deferDepth == 0)
		SceneHost::processPending(data);
}

#undef CATALYST_ENTITY_DATA
