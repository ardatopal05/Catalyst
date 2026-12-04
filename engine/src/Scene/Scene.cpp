#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Physics.h"
#include "Catalyst/Reflection.h"
#include "Catalyst/Time.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Animation/AnimationSystem.h"
#include "Audio/AudioWorld.h"
#include "Core/Input/GameInput.h"
#include "GameUI/UISystem.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Prefab.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <unordered_map>

using namespace Catalyst;

namespace {
	entt::entity createEntityRecord(SceneData& data, UUID id, std::string_view name, entt::entity hint = entt::null) {
		entt::registry& registry = data.registry;
		const entt::entity entity = hint != entt::null ? registry.create(hint) : registry.create();
		registry.emplace<IDComponent>(entity, id);
		registry.emplace<NameComponent>(entity, std::string(name));
		Transform& transform = registry.emplace<Transform>(entity);
		SceneHost::bindTransform(transform, *data.owner, entity);
		registry.emplace<RelationshipComponent>(entity);
		registry.emplace<WorldTransformComponent>(entity);
		data.entitiesByID[id] = entity;
		return entity;
	}

	// Bir entity'nin bütün bileşenlerini (kimlik ve hiyerarşi hariç) başka bir entity'ye kopyalar. Behaviour'lar
	// kopyalanır; kopyalar henüz oluşturulmamış (onCreate çağrılmamış) sayılır. keepPrefabLinks: kimlikler aynı kalıyorsa
	// (sahnenin Play kopyası) prefab bağlantısı da kopyalanır; yeni kimlikli kopyada bağlantı geçersiz olurdu.
	void copyComponents(const SceneData& source, entt::entity from, SceneData& destination, entt::entity to, bool keepPrefabLinks) {
		const NameComponent& name = source.registry.get<NameComponent>(from);
		NameComponent& targetName = destination.registry.get<NameComponent>(to);
		targetName.tag = name.tag;
		targetName.active = name.active;
		targetName.layer = name.layer;
		for (const ComponentType& type : ComponentRegistry::getBuiltinTypes()) {
			if (type.has(source.registry, from))
				type.copy(source.registry, from, destination.registry, to);
		}
		if (const UnresolvedDataComponent* unresolved = source.registry.try_get<UnresolvedDataComponent>(from))
			destination.registry.emplace_or_replace<UnresolvedDataComponent>(to, *unresolved);
		if (keepPrefabLinks) {
			if (const PrefabInstanceComponent* link = source.registry.try_get<PrefabInstanceComponent>(from))
				destination.registry.emplace_or_replace<PrefabInstanceComponent>(to, *link);
			if (const MissingPrefabComponent* missing = source.registry.try_get<MissingPrefabComponent>(from))
				destination.registry.emplace_or_replace<MissingPrefabComponent>(to, *missing);
		}
		if (const ScriptComponent* scripts = source.registry.try_get<ScriptComponent>(from)) {
			ScriptComponent copy;
			for (const ScriptInstance& instance : scripts->scripts) {
				if (instance.pendingRemoval || !instance.behaviour)
					continue;
				std::unique_ptr<Behaviour> clone = instance.type->clone(*instance.behaviour);
				if (!clone) {
					CATALYST_CORE_WARN("Sahne kopyalanırken '{0}' kopyalanamadı (kopyalanamayan bir tip); yeniden oluşturuldu.", instance.type->name);
					clone = instance.type->create();
				}
				SceneHost::bindBehaviour(*clone, *destination.owner, to);
				copy.scripts.push_back({ std::move(clone), instance.type });
			}
			if (!copy.scripts.empty())
				destination.registry.emplace<ScriptComponent>(to, std::move(copy));
		}
	}

	// Oyun çalışıyorsa yeni entity'lerin Behaviour'ları hemen oluşturulur (Unity'deki Awake); onStart bir sonraki
	// güncellemede.
	void createNewBehaviours(SceneData& data, const std::vector<entt::entity>& entities) {
		if (!data.running)
			return;
		entt::registry& registry = data.registry;
		++data.deferDepth;
		for (const entt::entity entity : entities) {
			if (!registry.valid(entity))
				continue;
			for (size_t i = 0;; ++i) {
				ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
				if (!scripts || i >= scripts->scripts.size())
					break;
				ScriptInstance& instance = scripts->scripts[i];
				if (instance.created || instance.pendingRemoval)
					continue;
				instance.created = true;
				instance.behaviour->onCreate();
			}
		}
		--data.deferDepth;
		if (data.deferDepth == 0)
			SceneHost::processPending(data);
	}

	void remapObjectEntityFields(const Reflection::TypeInfo& type, void* object, const std::function<Entity(const Entity&)>& map) {
		for (const Reflection::FieldInfo& field : type.fields) {
			void* address = field.getAddress(object);
			if (field.kind == Reflection::FieldKind::Entity) {
				Entity& reference = *static_cast<Entity*>(address);
				reference = map(reference);
			}
			else if (field.kind == Reflection::FieldKind::Array && field.elementKind == Reflection::FieldKind::Entity) {
				for (size_t i = 0, count = field.array.getSize(address); i < count; ++i) {
					Entity& reference = *static_cast<Entity*>(field.array.getElement(address, i));
					reference = map(reference);
				}
			}
		}
	}

	// Entity alanı olan yerleşik bileşenler (ör. SkinnedMeshRenderer'ın kemikleri): bir kez bulunur.
	const std::vector<std::pair<const ComponentType*, const Reflection::TypeInfo*>>& builtinTypesWithEntityFields() {
		static const auto types = [] {
			std::vector<std::pair<const ComponentType*, const Reflection::TypeInfo*>> result;
			for (const ComponentType& component : ComponentRegistry::getBuiltinTypes()) {
				const Reflection::TypeInfo* type = Reflection::findType(component.name);
				if (!type)
					continue;
				const bool hasEntityField = std::any_of(type->fields.begin(), type->fields.end(), [](const Reflection::FieldInfo& field) {
					return field.kind == Reflection::FieldKind::Entity
						|| (field.kind == Reflection::FieldKind::Array && field.elementKind == Reflection::FieldKind::Entity);
				});
				if (hasEntityField)
					result.emplace_back(&component, type);
			}
			return result;
		}();
		return types;
	}

	// Bir entity'nin bileşenlerindeki ve Behaviour'larındaki Entity alanlarını (ve Entity dizilerini) map'ler (reflection ile).
	void remapEntityFields(SceneData& data, entt::entity entity, const std::function<Entity(const Entity&)>& map) {
		for (const auto& [component, type] : builtinTypesWithEntityFields()) {
			if (void* object = component->has(data.registry, entity) ? component->get(data.registry, entity) : nullptr)
				remapObjectEntityFields(*type, object, map);
		}
		ScriptComponent* scripts = data.registry.try_get<ScriptComponent>(entity);
		if (!scripts)
			return;
		for (ScriptInstance& instance : scripts->scripts) {
			const Reflection::TypeInfo* type = instance.behaviour ? Reflection::findType(instance.type->name) : nullptr;
			if (type)
				remapObjectEntityFields(*type, static_cast<Behaviour*>(instance.behaviour.get()), map);
		}
	}
}

// --- Scene ---

Scene::Scene(std::string_view name) : m_data(std::make_unique<SceneData>()) {
	m_data->owner = this;
	m_data->name = name;
}

Scene::~Scene() {
	if (m_data->running)
		SceneHost::stopRuntime(*this);
}

const std::string& Scene::getName() const {
	return m_data->name;
}

void Scene::setName(std::string_view name) {
	m_data->name = name;
}

Entity Scene::createEntity(std::string_view name) {
	return createEntity(name, Entity());
}

Entity Scene::createEntity(std::string_view name, Entity parent) {
	SceneData& data = *m_data;
	const entt::entity entity = createEntityRecord(data, UUID(), name);
	entt::entity parentHandle = entt::null;
	if (parent.isValid()) {
		if (parent.m_scene == this)
			parentHandle = SceneHost::getHandle(parent);
		else
			CATALYST_CORE_ERROR("Scene::createEntity: parent '{0}' başka bir sahnede; '{1}' kök olarak oluşturuldu.", parent.getName(), name);
	}
	attachToParent(data, entity, parentHandle);
	return SceneHost::makeEntity(*this, entity);
}

Entity Scene::createPrimitive(PrimitiveType type, Entity parent) {
	static constexpr const char* Names[] = { "Cube", "Sphere", "Capsule", "Plane", "Quad" };
	const auto index = static_cast<size_t>(type);
	const Entity entity = createEntity(index < std::size(Names) ? Names[index] : "Primitive", parent);
	MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
	renderer.mesh = Mesh::primitive(type);
	renderer.materials = { Material::defaultMaterial() };
	// Unity'deki gibi şekline uygun collider (fizik ve ileride ışın sorguları için; RigidBody eklenmedikçe statik).
	switch (type) {
	case PrimitiveType::Cube:
		entity.addComponent<BoxCollider>();
		break;
	case PrimitiveType::Sphere:
		entity.addComponent<SphereCollider>();
		break;
	case PrimitiveType::Capsule:
		entity.addComponent<CapsuleCollider>();
		break;
	case PrimitiveType::Plane: {
		// 10 x 10 düzlem: üst yüzü düzlemin kendisinde, ince bir kutu
		BoxCollider& box = entity.addComponent<BoxCollider>();
		box.size = Vector3(10.0f, 0.1f, 10.0f);
		box.center = Vector3(0.0f, -0.05f, 0.0f);
		break;
	}
	default:
		break;
	}
	return entity;
}

void Scene::destroy(Entity entity) {
	if (!entity.isValid() || entity.m_scene != this)
		return;
	SceneData& data = *m_data;
	data.pendingDestroys.push_back(SceneHost::getHandle(entity));
	if (data.deferDepth == 0)
		SceneHost::processPending(data);
}

Entity Scene::instantiate(Entity original) {
	if (!original.isValid())
		return {};
	if (original.m_scene != this) {
		CATALYST_CORE_ERROR("Scene::instantiate: '{0}' başka bir sahnede.", original.getName());
		return {};
	}
	SceneData& data = *m_data;
	entt::registry& registry = data.registry;
	std::vector<entt::entity> subtree;
	collectSubtree(registry, SceneHost::getHandle(original), subtree);

	std::unordered_map<entt::entity, entt::entity> mapping;
	std::vector<entt::entity> created;
	created.reserve(subtree.size());
	for (const entt::entity source : subtree) {
		const entt::entity copy = createEntityRecord(data, UUID(), registry.get<NameComponent>(source).name);
		mapping[source] = copy;
		copyComponents(data, source, data, copy, false);
		const entt::entity sourceParent = registry.get<RelationshipComponent>(source).parent;
		const auto parent = mapping.find(sourceParent);
		attachToParent(data, copy, source == subtree.front() ? sourceParent : (parent != mapping.end() ? parent->second : entt::null));
		created.push_back(copy);
	}

	// Kopyaların bileşenleri ve script'leri asıl alt ağaçtaki bir entity'yi gösteriyorsa kopyasını göstersin (Unity'deki
	// Instantiate gibi: kopyalanan karakterin kemikleri kendi kemikleri olur).
	for (const entt::entity entity : created) {
		remapEntityFields(data, entity, [&](const Entity& reference) {
			if (reference.getScene() != this || !reference.isValid())
				return reference;
			const auto it = mapping.find(SceneHost::getHandle(reference));
			return it != mapping.end() ? SceneHost::makeEntity(*this, it->second) : reference;
		});
	}

	const Entity result = SceneHost::makeEntity(*this, created.front());
	createNewBehaviours(data, created);
	return result;
}

Entity Scene::instantiate(const Prefab& prefab, Entity parent) {
	if (parent.isValid() && parent.m_scene != this) {
		CATALYST_CORE_ERROR("Scene::instantiate: parent '{0}' başka bir sahnede.", parent.getName());
		return {};
	}
	const Entity root = PrefabUtility::instantiate(*this, prefab.getID(), parent);
	if (!root) {
		CATALYST_CORE_ERROR("Scene::instantiate: prefab bulunamadı ({0:016X}).", prefab.getID().getValue());
		return {};
	}
	std::vector<entt::entity> created;
	collectSubtree(m_data->registry, SceneHost::getHandle(root), created);
	createNewBehaviours(*m_data, created);
	return root;
}

Entity Scene::instantiate(const Prefab& prefab, const Vector3& position, const Quaternion& rotation, Entity parent) {
	if (parent.isValid() && parent.m_scene != this) {
		CATALYST_CORE_ERROR("Scene::instantiate: parent '{0}' başka bir sahnede.", parent.getName());
		return {};
	}
	const Entity root = PrefabUtility::instantiate(*this, prefab.getID(), parent);
	if (!root) {
		CATALYST_CORE_ERROR("Scene::instantiate: prefab bulunamadı ({0:016X}).", prefab.getID().getValue());
		return {};
	}
	// onCreate yeni konumu görsün.
	root.getTransform().position = position;
	root.getTransform().rotation = rotation;
	SceneHost::updateTransforms(*this);
	std::vector<entt::entity> created;
	collectSubtree(m_data->registry, SceneHost::getHandle(root), created);
	createNewBehaviours(*m_data, created);
	return root;
}

Entity Scene::findByName(std::string_view name) const {
	const SceneData& data = *m_data;
	// Hiyerarşi sırasıyla (kökler ve altları), Unity'deki gibi ilk bulunan.
	std::vector<entt::entity> order;
	for (entt::entity root = data.firstRoot; root != entt::null; root = data.registry.get<RelationshipComponent>(root).nextSibling)
		collectSubtree(data.registry, root, order);
	for (const entt::entity entity : order) {
		if (data.registry.get<NameComponent>(entity).name == name)
			return SceneHost::makeEntity(*this, entity);
	}
	return {};
}

Entity Scene::findByID(UUID id) const {
	const auto it = m_data->entitiesByID.find(id);
	return it != m_data->entitiesByID.end() ? SceneHost::makeEntity(*this, it->second) : Entity();
}

std::vector<Entity> Scene::getRootEntities() const {
	const SceneData& data = *m_data;
	std::vector<Entity> roots;
	roots.reserve(data.rootCount);
	for (entt::entity root = data.firstRoot; root != entt::null; root = data.registry.get<RelationshipComponent>(root).nextSibling)
		roots.push_back(SceneHost::makeEntity(*this, root));
	return roots;
}

size_t Scene::getEntityCount() const {
	return m_data->registry.storage<IDComponent>().size();
}

Environment& Scene::getEnvironment() {
	return m_data->environment;
}

const Environment& Scene::getEnvironment() const {
	return m_data->environment;
}

std::vector<Entity> Scene::findEntitiesWithBuiltin(Detail::ComponentId id) const {
	const ComponentType& type = ComponentRegistry::get(id);
	std::vector<Entity> result;
	for (const entt::entity entity : m_data->registry.view<IDComponent>()) {
		if (type.has(m_data->registry, entity))
			result.push_back(SceneHost::makeEntity(*this, entity));
	}
	return result;
}

std::vector<Entity> Scene::getEntitiesWithBehaviours() const {
	std::vector<Entity> result;
	for (const entt::entity entity : m_data->registry.view<ScriptComponent>())
		result.push_back(SceneHost::makeEntity(*this, entity));
	return result;
}

// --- SceneHost ---

Entity SceneHost::createEntity(Scene& scene, UUID id, std::string_view name, Entity parent) {
	SceneData& data = *scene.m_data;
	if (!id.isValid() || data.entitiesByID.contains(id))
		return {};
	const entt::entity entity = createEntityRecord(data, id, name);
	attachToParent(data, entity, parent.isValid() && parent.getScene() == &scene ? getHandle(parent) : entt::null);
	return makeEntity(scene, entity);
}

const Detail::BehaviourType* SceneHost::getBehaviourType(Entity entity, size_t index) {
	if (!entity)
		return nullptr;
	const ScriptComponent* scripts = getRegistry(*entity.getScene()).try_get<ScriptComponent>(getHandle(entity));
	return scripts && index < scripts->scripts.size() ? scripts->scripts[index].type : nullptr;
}

void SceneHost::removeBehaviour(Entity entity, size_t index) {
	if (Behaviour* behaviour = entity.getBehaviour(index))
		entity.removeBehaviour(*behaviour);
}

void SceneHost::moveBehaviour(Entity entity, size_t from, size_t to) {
	if (!entity)
		return;
	ScriptComponent* scripts = getRegistry(*entity.getScene()).try_get<ScriptComponent>(getHandle(entity));
	if (!scripts || from >= scripts->scripts.size() || from == to)
		return;
	to = std::min(to, scripts->scripts.size() - 1);
	auto& list = scripts->scripts;
	if (from < to)
		std::rotate(list.begin() + static_cast<ptrdiff_t>(from), list.begin() + static_cast<ptrdiff_t>(from) + 1, list.begin() + static_cast<ptrdiff_t>(to) + 1);
	else
		std::rotate(list.begin() + static_cast<ptrdiff_t>(to), list.begin() + static_cast<ptrdiff_t>(from), list.begin() + static_cast<ptrdiff_t>(from) + 1);
}

size_t SceneHost::getSiblingIndex(Entity entity) {
	if (!entity)
		return 0;
	const entt::registry& registry = getRegistry(*entity.getScene());
	size_t index = 0;
	for (entt::entity sibling = registry.get<RelationshipComponent>(getHandle(entity)).previousSibling; sibling != entt::null;
		sibling = registry.get<RelationshipComponent>(sibling).previousSibling)
		++index;
	return index;
}

void SceneHost::setSiblingIndex(Entity entity, size_t index) {
	if (!entity || getSiblingIndex(entity) == index)
		return;
	SceneData& data = getData(*entity.getScene());
	const entt::entity handle = getHandle(entity);
	const entt::entity parent = data.registry.get<RelationshipComponent>(handle).parent;
	detachFromParent(data, handle);
	entt::entity before = parent != entt::null ? data.registry.get<RelationshipComponent>(parent).firstChild : data.firstRoot;
	for (size_t i = 0; i < index && before != entt::null; ++i)
		before = data.registry.get<RelationshipComponent>(before).nextSibling;
	insertBeforeSibling(data, handle, parent, before);
}

void SceneHost::bindTransform(Transform& transform, Scene& scene, entt::entity entity) {
	transform.m_scene = &scene;
	transform.m_entity = static_cast<uint32_t>(entity);
}

void SceneHost::bindBehaviour(Behaviour& behaviour, Scene& scene, entt::entity entity) {
	behaviour.m_entity = makeEntity(scene, entity);
}

std::unique_ptr<Scene> SceneHost::copy(const Scene& source) {
	CATALYST_PROFILE_FUNCTION();
	auto result = std::make_unique<Scene>(source.getName());
	const SceneData& from = *source.m_data;
	SceneData& to = *result->m_data;
	to.environment = from.environment;

	// Hiyerarşi sırasıyla: her entity'nin parent'ı kendisinden önce oluşur, kardeş sırası korunur. Entity numaraları da
	// mümkünse aynı tutulur (registry'nin create(hint)'i).
	std::vector<entt::entity> order;
	for (entt::entity root = from.firstRoot; root != entt::null; root = from.registry.get<RelationshipComponent>(root).nextSibling)
		collectSubtree(from.registry, root, order);

	std::unordered_map<entt::entity, entt::entity> mapping;
	mapping.reserve(order.size());
	for (const entt::entity entity : order) {
		const entt::entity copy = createEntityRecord(to, from.registry.get<IDComponent>(entity).id, from.registry.get<NameComponent>(entity).name, entity);
		mapping[entity] = copy;
		copyComponents(from, entity, to, copy, true);
		const entt::entity parent = from.registry.get<RelationshipComponent>(entity).parent;
		attachToParent(to, copy, parent != entt::null ? mapping.at(parent) : entt::null);
	}
	// Bileşenlerin ve script'lerin Entity alanları kopyada kopya sahnedeki entity'yi göstersin (yoksa Play kopyası düzenlenen
	// sahneyi değiştirirdi).
	for (const auto& [original, copy] : mapping) {
		remapEntityFields(to, copy, [&](const Entity& reference) {
			if (reference.getScene() != &source)
				return reference;
			return reference.isValid() ? result->findByID(reference.getID()) : Entity();
		});
	}
	updateWorldTransforms(to);
	return result;
}

void SceneHost::startRuntime(Scene& scene) {
	SceneData& data = *scene.m_data;
	if (data.running)
		return;
	CATALYST_PROFILE_FUNCTION();
	data.running = true;
	// Her oyun normal hızla başlar (önceki oyunun duraklatması kalmasın).
	Time::setTimeScale(1.0f);
	// Fizik dünyası script'lerden önce: onCreate'te RigidBody'nin gövdesi var (ve Physics:: sorguları çalışır).
	if (!data.physics) {
		data.physics = std::make_shared<PhysicsWorld>(scene);
		data.physics->syncBodies();
	}
	// Ses dünyası da script'lerden önce (onCreate'te Audio:: çalışır); playOnStart onCreate'lerden sonra, onStart'lardan önce.
	if (!data.audio)
		data.audio = std::make_shared<AudioWorld>(scene);
	const PhysicsWorld::CurrentScope physicsScope(data.physics.get());
	const AudioWorld::CurrentScope audioScope(data.audio.get());
	++data.deferDepth;
	std::vector<entt::entity> entities(data.registry.view<ScriptComponent>().begin(), data.registry.view<ScriptComponent>().end());
	for (const entt::entity entity : entities) {
		for (size_t i = 0;; ++i) {
			ScriptComponent* scripts = data.registry.valid(entity) ? data.registry.try_get<ScriptComponent>(entity) : nullptr;
			if (!scripts || i >= scripts->scripts.size())
				break;
			ScriptInstance& instance = scripts->scripts[i];
			if (instance.created || instance.pendingRemoval)
				continue;
			instance.created = true;
			instance.behaviour->onCreate();
		}
	}
	--data.deferDepth;
	if (data.deferDepth == 0)
		processPending(data);
	// playOnStart (Unity'deki Play On Awake gibi): onCreate'te değişen clip çalar, onStart'ta isPlaying() doğru; animasyonlar
	// ilk karelerinde.
	AnimationSystem::update(scene, 0.0f);
	updateWorldTransforms(data);
	data.audio->update();
}

void SceneHost::stopRuntime(Scene& scene) {
	SceneData& data = *scene.m_data;
	if (!data.running)
		return;
	CATALYST_PROFILE_FUNCTION();
	// onDestroy'larda da Physics:: sorguları çalışır (dünya en sonda yıkılır; kapsam yalnızca işaretçiyi geri koyar).
	const PhysicsWorld::CurrentScope physicsScope(data.physics.get());
	const AudioWorld::CurrentScope audioScope(data.audio.get());
	++data.deferDepth;
	std::vector<entt::entity> entities(data.registry.view<ScriptComponent>().begin(), data.registry.view<ScriptComponent>().end());
	for (const entt::entity entity : entities) {
		for (size_t i = 0;; ++i) {
			ScriptComponent* scripts = data.registry.valid(entity) ? data.registry.try_get<ScriptComponent>(entity) : nullptr;
			if (!scripts || i >= scripts->scripts.size())
				break;
			ScriptInstance& instance = scripts->scripts[i];
			if (!instance.created)
				continue;
			instance.created = false;
			instance.started = false;
			instance.behaviour->onDestroy();
		}
	}
	--data.deferDepth;
	data.running = false;
	if (data.deferDepth == 0)
		processPending(data);
	data.physics.reset();
	data.audio.reset();	// sahnenin bütün sesleri durur
}

void SceneHost::updateRuntime(Scene& scene, Timestep unscaled) {
	CATALYST_PROFILE_FUNCTION();
	SceneData& data = *scene.m_data;
	if (!data.running)
		startRuntime(scene);
	// Oyun zamanı: script'ler, fizik ve animasyonlar ölçekli süreyle (0: durur); arayüz ve girdi her frame çalışır.
	const Timestep ts(unscaled.getSeconds() * Time::getTimeScale());
	entt::registry& registry = data.registry;
	const PhysicsWorld::CurrentScope physicsScope(data.physics.get());
	const AudioWorld::CurrentScope audioScope(data.audio.get());
	// Arayüz script'lerden önce: yerleşim ve butonların durumu (wasClicked bu frame'in onUpdate'lerinde görünür).
	UISystem::update(scene, GameInput::getScreenSize());

	// Script'ler sırasında eklenen/silinen entity'ler bu listeyi bozmasın: önce bir kopya.
	std::vector<entt::entity> entities(registry.view<ScriptComponent>().begin(), registry.view<ScriptComponent>().end());
	++data.deferDepth;
	// 1) Bu frame başlayanların onStart'ı (Unity: bütün Start'lar Update'lerden önce).
	// 2) Sabit adımlar: her birinde onFixedUpdate'ler ve bir fizik adımı; sonra fiziğin Transform'ları (Unity'deki sıra).
	// 3) Hepsinin onUpdate'i. Her çağrıdan sonra bileşen yeniden alınır: Behaviour'lar bileşen ekleyebilir.
	for (int pass = 0; pass < 2; ++pass) {
		if (pass == 1)
			stepPhysics(scene, ts, entities);
		for (const entt::entity entity : entities) {
			if (!registry.valid(entity) || !isActiveInHierarchy(registry, entity))
				continue;
			for (size_t i = 0;; ++i) {
				ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
				if (!scripts || i >= scripts->scripts.size())
					break;
				ScriptInstance& instance = scripts->scripts[i];
				if (instance.pendingRemoval || !instance.behaviour->isEnabled())
					continue;
				Behaviour* behaviour = instance.behaviour.get();
				if (!instance.created) {
					instance.created = true;
					behaviour->onCreate();
					continue;	// bir sonraki frame başlar
				}
				if (pass == 0) {
					if (!instance.started) {
						instance.started = true;
						behaviour->onStart();
					}
				}
				else if (instance.started) {
					behaviour->onUpdate(ts);
				}
			}
		}
	}
	--data.deferDepth;
	processPending(data);
	// Animasyonlar onUpdate'lerden sonra (Unity'deki gibi: animasyonlu değerleri script'ler değil animasyon belirler).
	AnimationSystem::update(scene, ts.getSeconds());
	updateWorldTransforms(data);
	// Ses en sonda: bu frame'in istekleri (play, playOneShot) ve güncel konumlar.
	if (data.audio)
		data.audio->update();
}

void SceneHost::updateSimulation(Scene& scene, Timestep ts) {
	CATALYST_PROFILE_FUNCTION();
	SceneData& data = *scene.m_data;
	if (!data.physics) {
		data.physics = std::make_shared<PhysicsWorld>(scene);
		data.physics->syncBodies();
	}
	stepPhysics(scene, ts, {});
	updateWorldTransforms(data);
}

PhysicsWorld* SceneHost::getPhysics(Scene& scene) {
	return scene.m_data->physics.get();
}

AudioWorld* SceneHost::getAudio(Scene& scene) {
	return scene.m_data->audio.get();
}

void SceneHost::stepPhysics(Scene& scene, Timestep ts, const std::vector<entt::entity>& scripted) {
	SceneData& data = *scene.m_data;
	PhysicsWorld* physics = data.physics.get();
	if (!physics)
		return;
	entt::registry& registry = data.registry;
	const PhysicsSettings& settings = physics->getSettings();
	const float fixed = settings.fixedTimestep;
	physics->accumulator += ts.getSeconds();
	int steps = 0;
	while (physics->accumulator >= fixed && steps < settings.maxStepsPerFrame) {
		// onFixedUpdate (başlamış, etkin, aktif script'ler)
		for (const entt::entity entity : scripted) {
			if (!registry.valid(entity) || !isActiveInHierarchy(registry, entity))
				continue;
			for (size_t i = 0;; ++i) {
				ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
				if (!scripts || i >= scripts->scripts.size())
					break;
				ScriptInstance& instance = scripts->scripts[i];
				if (!instance.pendingRemoval && instance.started && instance.behaviour->isEnabled())
					instance.behaviour->onFixedUpdate(Timestep(fixed));
			}
		}
		// Script'lerin değiştirdikleri (taşınan nesneler, eklenen bileşenler) gövdelere; sonra adım.
		updateWorldTransforms(data);
		physics->syncBodies();
		physics->step(fixed);
		physics->accumulator -= fixed;
		++steps;
		// Temas olayları iki tarafın Behaviour'larına (Simulate'te script yok: atılır).
		std::vector<PhysicsEvent> events = physics->takeEvents();
		if (data.running && !events.empty())
			dispatchPhysicsEvents(scene, events);
	}
	if (steps == settings.maxStepsPerFrame && physics->accumulator > fixed)
		physics->accumulator = fixed;	// geride kalanı at (oyun yavaşlar ama donmaz)
	physics->writeTransforms(physics->accumulator / fixed);
}

void SceneHost::dispatchPhysicsEvents(Scene& scene, const std::vector<PhysicsEvent>& events) {
	CATALYST_PROFILE_FUNCTION();
	SceneData& data = *scene.m_data;
	entt::registry& registry = data.registry;
	using Type = PhysicsEvent::Type;
	// self: olayı alan, flip: çift b tarafından görülüyor (normal ve hız ters).
	const auto deliver = [&](const PhysicsEvent& event, uint32_t self, uint32_t other, bool flip) {
		const auto handle = static_cast<entt::entity>(self);
		if (!registry.valid(handle) || !registry.all_of<ScriptComponent>(handle) || !isActiveInHierarchy(registry, handle))
			return;
		const auto otherHandle = static_cast<entt::entity>(other);
		const Entity otherEntity = registry.valid(otherHandle) ? makeEntity(scene, otherHandle) : Entity();
		const Collision collision{ otherEntity, event.point, flip ? -event.normal : event.normal,
			flip ? -event.relativeVelocity : event.relativeVelocity };
		for (size_t i = 0;; ++i) {
			ScriptComponent* scripts = registry.valid(handle) ? registry.try_get<ScriptComponent>(handle) : nullptr;
			if (!scripts || i >= scripts->scripts.size())
				break;
			ScriptInstance& instance = scripts->scripts[i];
			if (instance.pendingRemoval || !instance.started || !instance.behaviour->isEnabled())
				continue;
			Behaviour& behaviour = *instance.behaviour;
			switch (event.type) {
			case Type::CollisionEnter: behaviour.onCollisionEnter(collision); break;
			case Type::CollisionStay: behaviour.onCollisionStay(collision); break;
			case Type::CollisionExit: behaviour.onCollisionExit(collision); break;
			case Type::TriggerEnter: behaviour.onTriggerEnter(otherEntity); break;
			case Type::TriggerStay: behaviour.onTriggerStay(otherEntity); break;
			case Type::TriggerExit: behaviour.onTriggerExit(otherEntity); break;
			}
		}
	};
	for (const PhysicsEvent& event : events) {
		deliver(event, event.a, event.b, false);
		deliver(event, event.b, event.a, true);
	}
}

void SceneHost::updateEditor(Scene& scene, Timestep) {
	updateWorldTransforms(*scene.m_data);
}

void SceneHost::updateTransforms(Scene& scene) {
	updateWorldTransforms(*scene.m_data);
}

Entity SceneHost::findMainCamera(const Scene& scene) {
	// Yalnızca kameralar gezilir (sahnedeki entity sayısından bağımsız). "İlk kamera": ilk eklenen.
	const entt::registry& registry = scene.m_data->registry;
	entt::entity first = entt::null;
	// EnTT view'ları sondan başa gezer: tersten gezmek eklenme sırasıdır (silme olmadıkça).
	const auto cameras = registry.view<const Camera>();
	for (auto it = cameras.rbegin(); it != cameras.rend(); ++it) {
		const entt::entity entity = *it;
		if (!isActiveInHierarchy(registry, entity))
			continue;
		if (registry.get<Camera>(entity).primary)
			return makeEntity(scene, entity);
		if (first == entt::null)
			first = entity;
	}
	return first != entt::null ? makeEntity(scene, first) : Entity();
}

void SceneHost::processPending(SceneData& data) {
	entt::registry& registry = data.registry;
	// onDestroy'lar yeni silme/kaldırma isteyebilir: liste boşalana kadar.
	while (!data.pendingDestroys.empty() || !data.pendingBehaviourRemovals.empty()) {
		++data.deferDepth;
		// Behaviour kaldırmaları
		std::vector<entt::entity> removals;
		removals.swap(data.pendingBehaviourRemovals);
		for (const entt::entity entity : removals) {
			// Önce onDestroy'lar (sahiplik hâlâ listede), sonra silme. Bileşen her çağrıdan sonra yeniden alınır.
			for (size_t i = 0;; ++i) {
				ScriptComponent* scripts = registry.valid(entity) ? registry.try_get<ScriptComponent>(entity) : nullptr;
				if (!scripts || i >= scripts->scripts.size())
					break;
				ScriptInstance& instance = scripts->scripts[i];
				if (instance.pendingRemoval && instance.created && data.running) {
					instance.created = false;
					instance.behaviour->onDestroy();
				}
			}
			ScriptComponent* scripts = registry.valid(entity) ? registry.try_get<ScriptComponent>(entity) : nullptr;
			if (!scripts)
				continue;
			std::erase_if(scripts->scripts, [](const ScriptInstance& instance) { return instance.pendingRemoval; });
			if (scripts->scripts.empty())
				registry.remove<ScriptComponent>(entity);
		}

		// Entity silmeleri (çocuklarıyla)
		std::vector<entt::entity> destroys;
		destroys.swap(data.pendingDestroys);
		for (const entt::entity root : destroys) {
			if (!registry.valid(root))
				continue;
			std::vector<entt::entity> subtree;
			collectSubtree(registry, root, subtree);
			if (data.running) {
				for (const entt::entity entity : subtree) {
					for (size_t i = 0;; ++i) {
						ScriptComponent* scripts = registry.try_get<ScriptComponent>(entity);
						if (!scripts || i >= scripts->scripts.size())
							break;
						ScriptInstance& instance = scripts->scripts[i];
						if (!instance.created)
							continue;
						instance.created = false;
						instance.behaviour->onDestroy();
					}
				}
			}
			// onDestroy içinde silinmiş ya da altına yeni entity eklenmiş olabilir.
			if (!registry.valid(root))
				continue;
			subtree.clear();
			collectSubtree(registry, root, subtree);
			detachFromParent(data, root);
			for (const entt::entity entity : subtree) {
				if (!registry.valid(entity))
					continue;
				data.entitiesByID.erase(registry.get<IDComponent>(entity).id);
				registry.destroy(entity);
			}
		}
		--data.deferDepth;
	}
}
