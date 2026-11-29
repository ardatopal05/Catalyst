#include "Scene/SceneData.h"
#include "Core/Profiler.h"
#include "Math/MathInterop.h"

#include <glm/gtc/quaternion.hpp>

using namespace Catalyst;

glm::mat4 Catalyst::computeLocalMatrix(const Transform& transform) {
	// T * R * S (önce ölçek, sonra dönüş, sonra öteleme).
	glm::mat4 matrix = glm::mat4_cast(toGlm(transform.rotation));
	matrix[0] *= transform.scale.x;
	matrix[1] *= transform.scale.y;
	matrix[2] *= transform.scale.z;
	matrix[3] = glm::vec4(toGlm(transform.position), 1.0f);
	return matrix;
}

glm::mat4 Catalyst::computeWorldMatrix(const entt::registry& registry, entt::entity entity) {
	glm::mat4 world = computeLocalMatrix(registry.get<Transform>(entity));
	for (entt::entity parent = registry.get<RelationshipComponent>(entity).parent; parent != entt::null;
		parent = registry.get<RelationshipComponent>(parent).parent) {
		world = computeLocalMatrix(registry.get<Transform>(parent)) * world;
	}
	return world;
}

Quaternion Catalyst::computeParentWorldRotation(const entt::registry& registry, entt::entity entity) {
	Quaternion rotation = Quaternion::identity;
	for (entt::entity parent = registry.get<RelationshipComponent>(entity).parent; parent != entt::null;
		parent = registry.get<RelationshipComponent>(parent).parent) {
		rotation = registry.get<Transform>(parent).rotation * rotation;
	}
	return rotation;
}

void Catalyst::updateWorldTransforms(SceneData& data) {
	CATALYST_PROFILE_FUNCTION();
	entt::registry& registry = data.registry;
	// Hızlı yol: hiyerarşi değişmediyse ve hiçbir yerel değer değişmediyse yapılacak bir şey yok (durağan sahneler,
	// aynı frame'deki ikinci görünüm). Değerler bellekte art arda gezilir; hiyerarşi yürünmez.
	if (data.transformsVersion == data.hierarchyVersion) {
		bool changed = false;
		for (const auto [entity, transform, world] : registry.view<const Transform, const WorldTransformComponent>().each()) {
			if (!world.initialized || transform.position != world.cachedPosition || transform.rotation != world.cachedRotation
				|| transform.scale != world.cachedScale) {
				changed = true;
				break;
			}
		}
		if (!changed)
			return;
	}
	data.transformsVersion = data.hierarchyVersion;
	struct Item {
		entt::entity entity;
		const glm::mat4* parentWorld;
		bool parentChanged;
		bool parentActive;
	};
	std::vector<Item> stack;
	stack.reserve(64);
	for (entt::entity root = data.firstRoot; root != entt::null; root = registry.get<RelationshipComponent>(root).nextSibling)
		stack.push_back({ root, nullptr, false, true });

	while (!stack.empty()) {
		const Item item = stack.back();
		stack.pop_back();
		const Transform& transform = registry.get<Transform>(item.entity);
		WorldTransformComponent& world = registry.get<WorldTransformComponent>(item.entity);

		const bool localChanged = !world.initialized || transform.position != world.cachedPosition || transform.rotation != world.cachedRotation
			|| transform.scale != world.cachedScale;
		const bool changed = localChanged || item.parentChanged;
		if (changed) {
			world.cachedPosition = transform.position;
			world.cachedRotation = transform.rotation;
			world.cachedScale = transform.scale;
			const glm::mat4 local = computeLocalMatrix(transform);
			world.world = item.parentWorld ? *item.parentWorld * local : local;
			world.normalMatrix = glm::transpose(glm::inverse(world.world));
			world.initialized = true;
		}
		world.activeInHierarchy = item.parentActive && registry.get<NameComponent>(item.entity).active;

		const RelationshipComponent& relationship = registry.get<RelationshipComponent>(item.entity);
		for (entt::entity child = relationship.firstChild; child != entt::null; child = registry.get<RelationshipComponent>(child).nextSibling)
			stack.push_back({ child, &world.world, changed, world.activeInHierarchy });
	}
}
