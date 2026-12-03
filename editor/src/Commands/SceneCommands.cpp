#include "Commands/SceneCommands.h"
#include "EditorContext.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Prefab.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"
#include "Serialization/Yaml.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	const ComponentRef TransformRef{ "Transform" };

	bool hasAncestorIn(Entity entity, const std::vector<Entity>& set) {
		for (Entity parent = entity.getParent(); parent; parent = parent.getParent()) {
			if (std::find(set.begin(), set.end(), parent) != set.end())
				return true;
		}
		return false;
	}

	// Seçimden sahnede artık olmayanları çıkarır.
	void pruneSelection(EditorContext& context) {
		std::vector<UUID> alive;
		for (const UUID id : context.selection.getEntities()) {
			if (context.editScene->findByID(id))
				alive.push_back(id);
		}
		if (alive.size() != context.selection.getEntities().size())
			context.selection.setEntities(std::move(alive));
	}
}

// --- Bileşen anlık görüntüleri ---

void* Catalyst::Editor::resolveComponent(Entity entity, const ComponentRef& component, const Reflection::TypeInfo** type) {
	if (type)
		*type = nullptr;
	if (!entity)
		return nullptr;
	if (component.behaviour) {
		Behaviour* behaviour = SceneHost::getBehaviour(entity, component.index);
		const Detail::BehaviourType* behaviourType = SceneHost::getBehaviourType(entity, component.index);
		if (!behaviour || !behaviourType || behaviourType->name != component.type)
			return nullptr;
		if (type)
			*type = Reflection::findType(behaviourType->name);
		return behaviour;
	}
	const ComponentType* builtin = ComponentRegistry::find(component.type);
	if (!builtin)
		return nullptr;
	entt::registry& registry = SceneHost::getRegistry(*entity.getScene());
	const entt::entity handle = SceneHost::getHandle(entity);
	if (!builtin->has(registry, handle))
		return nullptr;
	if (type)
		*type = Reflection::findType(component.type);
	return builtin->get(registry, handle);
}

std::string Catalyst::Editor::captureComponent(Entity entity, const ComponentRef& component) {
	const Reflection::TypeInfo* type = nullptr;
	void* object = resolveComponent(entity, component, &type);
	if (!object)
		return {};
	YAML::Emitter out;
	if (component.behaviour) {
		out << YAML::BeginMap;
		out << YAML::Key << "enabled" << YAML::Value << static_cast<Behaviour*>(object)->isEnabled();
		if (type) {
			out << YAML::Key << "fields" << YAML::Value;
			ReflectionSerializer::write(out, *type, object);
		}
		out << YAML::EndMap;
	}
	else if (type) {
		ReflectionSerializer::write(out, *type, object);
	}
	return out.c_str();
}

void Catalyst::Editor::applyComponent(Entity entity, const ComponentRef& component, const std::string& data) {
	const Reflection::TypeInfo* type = nullptr;
	void* object = resolveComponent(entity, component, &type);
	if (!object || data.empty())
		return;
	const std::optional<YAML::Node> node = Yaml::loadString(data);
	if (!node)
		return;
	if (component.behaviour) {
		bool enabled = true;
		if (Yaml::readKey(*node, "enabled", enabled))
			static_cast<Behaviour*>(object)->setEnabled(enabled);
		if (type && (*node)["fields"])
			ReflectionSerializer::read((*node)["fields"], *type, object, entity.getScene());
	}
	else if (type) {
		ReflectionSerializer::read(*node, *type, object, entity.getScene());
	}
}

// --- EntityPresenceCommand ---

std::unique_ptr<EntityPresenceCommand> EntityPresenceCommand::created(std::string name, const std::vector<Entity>& roots) {
	auto command = std::unique_ptr<EntityPresenceCommand>(new EntityPresenceCommand());
	command->m_name = std::move(name);
	command->m_createOnExecute = true;
	for (const Entity root : roots) {
		if (root)
			command->m_records.push_back({ root.getID(), SceneSerializer::serializeEntities(*root.getScene(), std::vector<Entity>{ root }),
				SceneHost::getSiblingIndex(root) });
	}
	std::stable_sort(command->m_records.begin(), command->m_records.end(), [](const Record& a, const Record& b) { return a.siblingIndex < b.siblingIndex; });
	return command;
}

std::unique_ptr<EntityPresenceCommand> EntityPresenceCommand::deleted(std::string name, const std::vector<Entity>& entities) {
	auto command = created(std::move(name), {});
	command->m_createOnExecute = false;
	command->m_firstExecute = false;
	for (const Entity entity : entities) {
		if (entity && !hasAncestorIn(entity, entities))
			command->m_records.push_back({ entity.getID(), SceneSerializer::serializeEntities(*entity.getScene(), std::vector<Entity>{ entity }),
				SceneHost::getSiblingIndex(entity) });
	}
	std::stable_sort(command->m_records.begin(), command->m_records.end(), [](const Record& a, const Record& b) { return a.siblingIndex < b.siblingIndex; });
	return command;
}

void EntityPresenceCommand::execute(EditorContext& context) {
	if (!m_createOnExecute) {
		remove(context);
		return;
	}
	if (m_firstExecute) {
		// Entity'ler zaten oluşturuldu (komut kaydı ardından geldi): yalnızca seçilir.
		m_firstExecute = false;
		std::vector<UUID> ids;
		for (const Record& record : m_records)
			ids.push_back(record.id);
		context.selection.setEntities(std::move(ids));
		return;
	}
	insert(context);
}

void EntityPresenceCommand::undo(EditorContext& context) {
	if (m_createOnExecute)
		remove(context);
	else
		insert(context);
}

void EntityPresenceCommand::insert(EditorContext& context) {
	Scene& scene = *context.editScene;
	std::vector<UUID> ids;
	for (const Record& record : m_records) {
		SceneSerializer::EntityReadOptions options;
		options.newIds = false;
		const std::vector<Entity> roots = SceneSerializer::deserializeEntities(scene, record.text, options);
		if (roots.empty())
			continue;
		SceneHost::setSiblingIndex(roots.front(), record.siblingIndex);
		ids.push_back(record.id);
	}
	context.selection.setEntities(std::move(ids));
}

void EntityPresenceCommand::remove(EditorContext& context) {
	Scene& scene = *context.editScene;
	for (auto it = m_records.rbegin(); it != m_records.rend(); ++it) {
		if (const Entity entity = scene.findByID(it->id))
			scene.destroy(entity);
	}
	pruneSelection(context);
}

// --- PrefabLinkCommand ---

std::vector<PrefabLinkCommand::Link> PrefabLinkCommand::capture(Entity root) {
	std::vector<Link> links;
	if (!root)
		return links;
	const entt::registry& registry = SceneHost::getRegistry(*root.getScene());
	std::vector<Entity> stack{ root };
	while (!stack.empty()) {
		const Entity entity = stack.back();
		stack.pop_back();
		Link link;
		link.entity = entity.getID();
		if (const PrefabInstanceComponent* component = registry.try_get<PrefabInstanceComponent>(SceneHost::getHandle(entity))) {
			link.linked = true;
			link.prefab = component->prefab;
			link.instance = component->instance;
			link.source = component->source;
		}
		links.push_back(link);
		for (const Entity child : entity.getChildren())
			stack.push_back(child);
	}
	return links;
}

void PrefabLinkCommand::apply(EditorContext& context, const std::vector<Link>& links) {
	Scene& scene = *context.editScene;
	entt::registry& registry = SceneHost::getRegistry(scene);
	for (const Link& link : links) {
		const Entity entity = scene.findByID(link.entity);
		if (!entity)
			continue;
		const entt::entity handle = SceneHost::getHandle(entity);
		if (!link.linked) {
			registry.remove<PrefabInstanceComponent>(handle);
			continue;
		}
		PrefabInstanceComponent component;
		component.prefab = link.prefab;
		component.instance = link.instance;
		component.source = link.source;
		if (link.instance == link.entity && context.assets)
			component.data = context.assets->getPrefab(link.prefab);
		registry.emplace_or_replace<PrefabInstanceComponent>(handle, std::move(component));
	}
}

// --- SubtreeReplaceCommand ---

void SubtreeReplaceCommand::execute(EditorContext& context) {
	if (m_firstExecute) {
		m_firstExecute = false;
		return;
	}
	replace(context, m_after);
}

void SubtreeReplaceCommand::replace(EditorContext& context, const std::string& text) {
	Scene& scene = *context.editScene;
	const Entity current = scene.findByID(m_root);
	if (!current)
		return;
	const size_t index = SceneHost::getSiblingIndex(current);
	scene.destroy(current);
	SceneSerializer::EntityReadOptions options;
	options.newIds = false;
	const std::vector<Entity> roots = SceneSerializer::deserializeEntities(scene, text, options);
	if (!roots.empty())
		SceneHost::setSiblingIndex(roots.front(), index);
	pruneSelection(context);
}

// --- ReparentCommand ---

ReparentCommand::ReparentCommand(std::vector<UUID> entities, UUID newParent, std::optional<size_t> insertIndex)
	: m_entities(std::move(entities)), m_newParent(newParent), m_insertIndex(insertIndex) {}

void ReparentCommand::execute(EditorContext& context) {
	Scene& scene = *context.editScene;
	if (!m_captured) {
		const Entity parent = scene.findByID(m_newParent);
		for (size_t i = 0; i < m_entities.size(); ++i) {
			const Entity entity = scene.findByID(m_entities[i]);
			State before;
			if (entity) {
				before.parent = entity.getParent() ? entity.getParent().getID() : UUID::invalid();
				before.index = SceneHost::getSiblingIndex(entity);
				before.transform = captureComponent(entity, TransformRef);
			}
			m_before.push_back(before);
			// Kendi altına taşınamaz.
			bool cycle = false;
			for (Entity ancestor = parent; ancestor; ancestor = ancestor.getParent())
				cycle |= ancestor == entity;
			if (entity && !cycle) {
				entity.setParent(parent, true);
				if (m_insertIndex)
					SceneHost::setSiblingIndex(entity, *m_insertIndex + i);
			}
		}
		for (const UUID id : m_entities) {
			const Entity entity = scene.findByID(id);
			State after;
			if (entity) {
				after.parent = entity.getParent() ? entity.getParent().getID() : UUID::invalid();
				after.index = SceneHost::getSiblingIndex(entity);
				after.transform = captureComponent(entity, TransformRef);
			}
			m_after.push_back(after);
		}
		m_captured = true;
		return;
	}
	for (size_t i = 0; i < m_entities.size(); ++i) {
		if (const Entity entity = scene.findByID(m_entities[i])) {
			entity.setParent(scene.findByID(m_after[i].parent), false);
			SceneHost::setSiblingIndex(entity, m_after[i].index);
			applyComponent(entity, TransformRef, m_after[i].transform);
		}
	}
}

void ReparentCommand::undo(EditorContext& context) {
	Scene& scene = *context.editScene;
	for (size_t i = m_entities.size(); i-- > 0;) {
		if (const Entity entity = scene.findByID(m_entities[i])) {
			entity.setParent(scene.findByID(m_before[i].parent), false);
			SceneHost::setSiblingIndex(entity, m_before[i].index);
			applyComponent(entity, TransformRef, m_before[i].transform);
		}
	}
}

// --- Diğerleri ---

void EntityHeaderCommand::execute(EditorContext& context) {
	if (const Entity entity = context.editScene->findByID(m_entity))
		m_after.apply(entity);
}

void EntityHeaderCommand::undo(EditorContext& context) {
	if (const Entity entity = context.editScene->findByID(m_entity))
		m_before.apply(entity);
}

void ComponentDataCommand::execute(EditorContext& context) {
	applyComponent(context.editScene->findByID(m_entity), m_component, m_after);
}

void ComponentDataCommand::undo(EditorContext& context) {
	applyComponent(context.editScene->findByID(m_entity), m_component, m_before);
}

void TransformsCommand::execute(EditorContext& context) {
	for (const Change& change : m_changes)
		applyComponent(context.editScene->findByID(change.entity), TransformRef, change.after);
}

void TransformsCommand::undo(EditorContext& context) {
	for (const Change& change : m_changes)
		applyComponent(context.editScene->findByID(change.entity), TransformRef, change.before);
}

void AddComponentCommand::execute(EditorContext& context) {
	const Entity entity = context.editScene->findByID(m_entity);
	if (!entity)
		return;
	if (m_behaviour) {
		if (const Detail::BehaviourType* type = ComponentRegistry::findBehaviourType(m_type)) {
			SceneHost::addBehaviour(entity, *type);
			m_index = SceneHost::getBehaviourCount(entity) - 1;
		}
	}
	else if (const ComponentType* type = ComponentRegistry::find(m_type)) {
		// Arayüz bileşenleri bir dikdörtgene yerleşir: RectTransform'u yoksa o da eklenir (aynı adımda geri alınır).
		const bool ui = m_type == "Canvas" || m_type == "UIImage" || m_type == "UIText" || m_type == "UIButton";
		m_addedRect = ui && !entity.hasComponent<RectTransform>();
		if (m_addedRect)
			entity.addComponent<RectTransform>();
		type->add(SceneHost::getRegistry(*context.editScene), SceneHost::getHandle(entity));
	}
}

void AddComponentCommand::undo(EditorContext& context) {
	const Entity entity = context.editScene->findByID(m_entity);
	if (!entity)
		return;
	if (m_behaviour)
		SceneHost::removeBehaviour(entity, m_index);
	else if (const ComponentType* type = ComponentRegistry::find(m_type))
		type->remove(SceneHost::getRegistry(*context.editScene), SceneHost::getHandle(entity));
	if (m_addedRect)
		entity.removeComponent<RectTransform>();
}

void RemoveComponentCommand::execute(EditorContext& context) {
	const Entity entity = context.editScene->findByID(m_entity);
	if (!entity)
		return;
	m_data = captureComponent(entity, m_component);
	if (m_component.behaviour)
		SceneHost::removeBehaviour(entity, m_component.index);
	else if (const ComponentType* type = ComponentRegistry::find(m_component.type))
		type->remove(SceneHost::getRegistry(*context.editScene), SceneHost::getHandle(entity));
}

void RemoveComponentCommand::undo(EditorContext& context) {
	const Entity entity = context.editScene->findByID(m_entity);
	if (!entity)
		return;
	if (m_component.behaviour) {
		const Detail::BehaviourType* type = ComponentRegistry::findBehaviourType(m_component.type);
		if (!type)
			return;
		SceneHost::addBehaviour(entity, *type);
		SceneHost::moveBehaviour(entity, SceneHost::getBehaviourCount(entity) - 1, m_component.index);
	}
	else if (const ComponentType* type = ComponentRegistry::find(m_component.type)) {
		type->add(SceneHost::getRegistry(*context.editScene), SceneHost::getHandle(entity));
	}
	applyComponent(entity, m_component, m_data);
}

void MoveBehaviourCommand::execute(EditorContext& context) {
	SceneHost::moveBehaviour(context.editScene->findByID(m_entity), m_from, m_to);
}

void MoveBehaviourCommand::undo(EditorContext& context) {
	SceneHost::moveBehaviour(context.editScene->findByID(m_entity), m_to, m_from);
}

void EnvironmentCommand::execute(EditorContext& context) {
	context.editScene->getEnvironment() = m_after;
}

void EnvironmentCommand::undo(EditorContext& context) {
	context.editScene->getEnvironment() = m_before;
}
