#include "Scene/SceneData.h"

using namespace Catalyst;

void Catalyst::attachToParent(SceneData& data, entt::entity child, entt::entity parent) {
	entt::registry& registry = data.registry;
	++data.hierarchyVersion;
	auto& relationship = registry.get<RelationshipComponent>(child);
	relationship.parent = parent;
	relationship.nextSibling = entt::null;

	entt::entity* first = &data.firstRoot;
	entt::entity* last = &data.lastRoot;
	if (parent != entt::null) {
		auto& parentRelationship = registry.get<RelationshipComponent>(parent);
		first = &parentRelationship.firstChild;
		last = &parentRelationship.lastChild;
		++parentRelationship.childCount;
	}
	else {
		++data.rootCount;
	}

	relationship.previousSibling = *last;
	if (*last != entt::null)
		registry.get<RelationshipComponent>(*last).nextSibling = child;
	else
		*first = child;
	*last = child;
}

void Catalyst::insertBeforeSibling(SceneData& data, entt::entity child, entt::entity parent, entt::entity before) {
	if (before == entt::null) {
		attachToParent(data, child, parent);
		return;
	}
	entt::registry& registry = data.registry;
	++data.hierarchyVersion;
	auto& relationship = registry.get<RelationshipComponent>(child);
	auto& next = registry.get<RelationshipComponent>(before);
	relationship.parent = parent;
	relationship.nextSibling = before;
	relationship.previousSibling = next.previousSibling;
	if (parent != entt::null) {
		auto& parentRelationship = registry.get<RelationshipComponent>(parent);
		++parentRelationship.childCount;
		if (parentRelationship.firstChild == before)
			parentRelationship.firstChild = child;
	}
	else {
		++data.rootCount;
		if (data.firstRoot == before)
			data.firstRoot = child;
	}
	if (next.previousSibling != entt::null)
		registry.get<RelationshipComponent>(next.previousSibling).nextSibling = child;
	next.previousSibling = child;
}

void Catalyst::detachFromParent(SceneData& data, entt::entity child) {
	entt::registry& registry = data.registry;
	++data.hierarchyVersion;
	auto& relationship = registry.get<RelationshipComponent>(child);

	entt::entity* first = &data.firstRoot;
	entt::entity* last = &data.lastRoot;
	if (relationship.parent != entt::null) {
		auto& parentRelationship = registry.get<RelationshipComponent>(relationship.parent);
		first = &parentRelationship.firstChild;
		last = &parentRelationship.lastChild;
		--parentRelationship.childCount;
	}
	else {
		--data.rootCount;
	}

	if (relationship.previousSibling != entt::null)
		registry.get<RelationshipComponent>(relationship.previousSibling).nextSibling = relationship.nextSibling;
	else
		*first = relationship.nextSibling;
	if (relationship.nextSibling != entt::null)
		registry.get<RelationshipComponent>(relationship.nextSibling).previousSibling = relationship.previousSibling;
	else
		*last = relationship.previousSibling;

	relationship.parent = entt::null;
	relationship.previousSibling = entt::null;
	relationship.nextSibling = entt::null;
}

bool Catalyst::isDescendantOf(const entt::registry& registry, entt::entity entity, entt::entity ancestor) {
	for (entt::entity current = registry.get<RelationshipComponent>(entity).parent; current != entt::null;
		current = registry.get<RelationshipComponent>(current).parent) {
		if (current == ancestor)
			return true;
	}
	return false;
}

void Catalyst::collectSubtree(const entt::registry& registry, entt::entity root, std::vector<entt::entity>& out) {
	const size_t begin = out.size();
	out.push_back(root);
	// Genişlik sırası değil önce-ebeveyn: her entity'nin çocukları kendisinden sonra gelir.
	for (size_t i = begin; i < out.size(); ++i) {
		for (entt::entity child = registry.get<RelationshipComponent>(out[i]).firstChild; child != entt::null;
			child = registry.get<RelationshipComponent>(child).nextSibling) {
			out.push_back(child);
		}
	}
}

bool Catalyst::isActiveInHierarchy(const entt::registry& registry, entt::entity entity) {
	for (entt::entity current = entity; current != entt::null; current = registry.get<RelationshipComponent>(current).parent) {
		if (!registry.get<NameComponent>(current).active)
			return false;
	}
	return true;
}
