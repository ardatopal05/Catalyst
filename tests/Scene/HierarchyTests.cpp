#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Math/MathInterop.h"
#include "Scene/SceneHost.h"

#include <cmath>

using namespace Catalyst;

namespace {
	bool nearVec(const Vector3& a, const Vector3& b, float epsilon = 1.0e-4f) {
		return std::abs(a.x - b.x) <= epsilon && std::abs(a.y - b.y) <= epsilon && std::abs(a.z - b.z) <= epsilon;
	}
	bool sameRotation(const Quaternion& a, const Quaternion& b) {
		return std::abs(Quaternion::dot(a, b)) > 0.9999f;
	}
	// SceneRenderer'ın kullandığı önbellekteki dünya konumu.
	Vector3 cachedWorldPosition(Entity entity) {
		const entt::registry& registry = SceneHost::getRegistry(*entity.getScene());
		return fromGlm(glm::vec3(registry.get<WorldTransformComponent>(SceneHost::getHandle(entity)).world[3]));
	}
}

TEST_SUITE("Hierarchy") {
	TEST_CASE("parent dönünce çocukları onunla birlikte döner") {
		Scene scene;
		const Entity parent = scene.createEntity("Platform");
		const Entity child = scene.createEntity("Küp", parent);
		const Entity grandchild = scene.createEntity("Küçük küp", child);
		parent.getTransform().position = { 0.0f, 1.0f, 0.0f };
		child.getTransform().position = { 2.0f, 0.0f, 0.0f };
		grandchild.getTransform().position = { 0.0f, 0.0f, -1.0f };

		CHECK(nearVec(child.getTransform().getWorldPosition(), { 2.0f, 1.0f, 0.0f }));
		parent.getTransform().rotate(Vector3::up, 90.0f);
		// Yerel değerler aynı, dünyadakiler parent'la birlikte döndü.
		CHECK(child.getTransform().position == Vector3(2.0f, 0.0f, 0.0f));
		CHECK(nearVec(child.getTransform().getWorldPosition(), { 0.0f, 1.0f, -2.0f }));
		CHECK(nearVec(grandchild.getTransform().getWorldPosition(), { -1.0f, 1.0f, -2.0f }));
		CHECK(nearVec(child.getTransform().forward(), Vector3::left));

		// Önbellek (render) de aynı sonucu verir.
		SceneHost::updateTransforms(scene);
		CHECK(nearVec(cachedWorldPosition(grandchild), { -1.0f, 1.0f, -2.0f }));
		parent.getTransform().rotate(Vector3::up, 90.0f);
		SceneHost::updateTransforms(scene);
		CHECK(nearVec(cachedWorldPosition(grandchild), { -2.0f, 1.0f, 1.0f }));

		// Ölçek de çocuklara geçer.
		parent.getTransform().scale = Vector3(2.0f);
		CHECK(nearVec(child.getTransform().getWorldScale(), Vector3(2.0f)));
	}

	TEST_CASE("setParent dünyadaki dönüşümü korur (ya da istenirse yerel değerleri)") {
		Scene scene;
		const Entity parent = scene.createEntity("P");
		parent.getTransform().position = { 5.0f, 0.0f, 0.0f };
		parent.getTransform().rotate(Vector3::up, 45.0f);
		parent.getTransform().scale = Vector3(2.0f);
		const Entity entity = scene.createEntity("E");
		entity.getTransform().position = { 1.0f, 2.0f, 3.0f };
		entity.getTransform().rotate(Vector3::right, 30.0f);

		const Vector3 worldPosition = entity.getTransform().getWorldPosition();
		const Quaternion worldRotation = entity.getTransform().getWorldRotation();
		entity.setParent(parent);
		CHECK(entity.getParent() == parent);
		CHECK(parent.getChildCount() == 1);
		CHECK(nearVec(entity.getTransform().getWorldPosition(), worldPosition));
		CHECK(sameRotation(entity.getTransform().getWorldRotation(), worldRotation));
		CHECK(scene.getRootEntities().size() == 1);

		// Köke geri: yine dünyada aynı yerde
		entity.setParent(Entity());
		CHECK_FALSE(entity.getParent().isValid());
		CHECK(nearVec(entity.getTransform().position, worldPosition));

		// keepWorldTransform = false: yerel değerler korunur
		entity.setParent(parent, false);
		CHECK(nearVec(entity.getTransform().position, worldPosition));
		CHECK_FALSE(nearVec(entity.getTransform().getWorldPosition(), worldPosition));
	}

	TEST_CASE("döngü oluşturan parent reddedilir") {
		Scene scene;
		const Entity a = scene.createEntity("A");
		const Entity b = scene.createEntity("B", a);
		const Entity c = scene.createEntity("C", b);
		a.setParent(c);	// A, torununun çocuğu olamaz
		CHECK_FALSE(a.getParent().isValid());
		a.setParent(a);
		CHECK_FALSE(a.getParent().isValid());
		CHECK(c.getParent() == b);
	}

	TEST_CASE("çocuklar: sıra, isimle bulma, parent silinince silinirler") {
		Scene scene;
		const Entity parent = scene.createEntity("P");
		const Entity first = scene.createEntity("1", parent);
		const Entity second = scene.createEntity("2", parent);
		const Entity third = scene.createEntity("3", parent);
		const Entity grandchild = scene.createEntity("2.1", second);
		REQUIRE(parent.getChildCount() == 3);
		CHECK(parent.getChild(0) == first);
		CHECK(parent.getChild(2) == third);
		CHECK_FALSE(parent.getChild(3).isValid());
		CHECK(parent.findChild("2") == second);
		CHECK(parent.getChildren() == std::vector<Entity>{ first, second, third });

		scene.destroy(second);
		CHECK_FALSE(second.isValid());
		CHECK_FALSE(grandchild.isValid());
		CHECK(parent.getChildren() == std::vector<Entity>{ first, third });

		scene.destroy(parent);
		CHECK_FALSE(first.isValid());
		CHECK_FALSE(third.isValid());
		CHECK(scene.getEntityCount() == 0);
	}

	TEST_CASE("pasif parent'ın çocukları da pasif sayılır") {
		Scene scene;
		const Entity parent = scene.createEntity("P");
		const Entity child = scene.createEntity("C", parent);
		CHECK(child.isActiveInHierarchy());
		parent.setActive(false);
		CHECK(child.isActive());
		CHECK_FALSE(child.isActiveInHierarchy());
		SceneHost::updateTransforms(scene);
		CHECK_FALSE(SceneHost::getRegistry(scene).get<WorldTransformComponent>(SceneHost::getHandle(child)).activeInHierarchy);
	}

	TEST_CASE("dünya uzayında taşıma, döndürme ve bakma") {
		Scene scene;
		const Entity parent = scene.createEntity("P");
		parent.getTransform().position = { 10.0f, 0.0f, 0.0f };
		parent.getTransform().rotate(Vector3::up, 90.0f);
		const Entity child = scene.createEntity("C", parent);
		Transform& transform = child.getTransform();

		transform.setWorldPosition({ 0.0f, 0.0f, 0.0f });
		CHECK(nearVec(transform.getWorldPosition(), Vector3::zero));
		transform.translate({ 1.0f, 0.0f, 0.0f }, Space::World);
		CHECK(nearVec(transform.getWorldPosition(), { 1.0f, 0.0f, 0.0f }));
		// Self: çocuğun ileri yönü parent'la birlikte döndü (dünyada -X)
		transform.translate(Vector3::forward);
		CHECK(nearVec(transform.getWorldPosition(), Vector3::zero));

		transform.setWorldRotation(Quaternion::identity);
		CHECK(nearVec(transform.forward(), Vector3::forward));
		transform.rotate(Vector3::up, 90.0f, Space::World);
		CHECK(nearVec(transform.forward(), Vector3::left));

		transform.lookAt({ 0.0f, 0.0f, 5.0f });
		CHECK(nearVec(transform.forward(), Vector3::back));
		CHECK(nearVec(transform.transformDirection(Vector3::forward), Vector3::back));
		CHECK(nearVec(transform.inverseTransformDirection(Vector3::back), Vector3::forward));
	}

	TEST_CASE("kardeş sırası okunur ve değiştirilir (kökler ve çocuklar)") {
		Scene scene;
		const Entity a = scene.createEntity("A"), b = scene.createEntity("B"), c = scene.createEntity("C");
		CHECK(SceneHost::getSiblingIndex(c) == 2);
		SceneHost::setSiblingIndex(c, 0);
		std::vector<Entity> roots = scene.getRootEntities();
		REQUIRE(roots.size() == 3);
		CHECK(roots[0] == c);
		CHECK(roots[1] == a);
		CHECK(roots[2] == b);
		SceneHost::setSiblingIndex(c, 99);	// fazla büyük: sona
		roots = scene.getRootEntities();
		CHECK(roots[2] == c);

		const Entity x = scene.createEntity("X", a), y = scene.createEntity("Y", a), z = scene.createEntity("Z", a);
		SceneHost::setSiblingIndex(z, 1);
		CHECK(a.getChild(0) == x);
		CHECK(a.getChild(1) == z);
		CHECK(a.getChild(2) == y);
		CHECK(a.getChildCount() == 3);
		SceneHost::setSiblingIndex(x, 2);
		CHECK(a.getChild(2) == x);
		CHECK(SceneHost::getSiblingIndex(y) == 1);
	}
}
