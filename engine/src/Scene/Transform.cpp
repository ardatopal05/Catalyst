#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"
#include "Scene/SceneHost.h"

#include <cmath>

using namespace Catalyst;

Transform::Transform(const Vector3& initialPosition, const Quaternion& initialRotation, const Vector3& initialScale)
	: position(initialPosition), rotation(initialRotation), scale(initialScale) {}

Transform::Transform(const Transform& other) : position(other.position), rotation(other.rotation), scale(other.scale) {}

Transform& Transform::operator=(const Transform& other) {
	position = other.position;
	rotation = other.rotation;
	scale = other.scale;
	return *this;
}

Entity Transform::getOwner() const {
	if (!m_scene)
		return {};
	const Entity owner = SceneHost::makeEntity(*m_scene, static_cast<entt::entity>(m_entity));
	return owner.isValid() ? owner : Entity();
}

Vector3 Transform::getEulerAngles() const {
	return rotation.getEulerAngles();
}

void Transform::setEulerAngles(const Vector3& degrees) {
	rotation = Quaternion::euler(degrees);
}

Matrix4 Transform::getLocalMatrix() const {
	return fromGlm(computeLocalMatrix(*this));
}

Matrix4 Transform::getParentWorldMatrix() const {
	const Entity owner = getOwner();
	if (!owner)
		return Matrix4::identity;
	const entt::registry& registry = SceneHost::getRegistry(*m_scene);
	const entt::entity parent = registry.get<RelationshipComponent>(SceneHost::getHandle(owner)).parent;
	return parent != entt::null ? fromGlm(computeWorldMatrix(registry, parent)) : Matrix4::identity;
}

Matrix4 Transform::getWorldMatrix() const {
	const Entity owner = getOwner();
	if (!owner)
		return getLocalMatrix();
	return fromGlm(computeWorldMatrix(SceneHost::getRegistry(*m_scene), SceneHost::getHandle(owner)));
}

Quaternion Transform::getParentWorldRotation() const {
	const Entity owner = getOwner();
	return owner ? computeParentWorldRotation(SceneHost::getRegistry(*m_scene), SceneHost::getHandle(owner)) : Quaternion::identity;
}

Vector3 Transform::getWorldPosition() const {
	return getWorldMatrix().getPosition();
}

void Transform::setWorldPosition(const Vector3& worldPosition) {
	const Entity owner = getOwner();
	if (!owner || !owner.getParent()) {
		position = worldPosition;
		return;
	}
	position = getParentWorldMatrix().inverse().multiplyPoint(worldPosition);
}

Quaternion Transform::getWorldRotation() const {
	return (getParentWorldRotation() * rotation).normalized();
}

void Transform::setWorldRotation(const Quaternion& worldRotation) {
	rotation = (Quaternion::inverse(getParentWorldRotation()) * worldRotation).normalized();
}

Vector3 Transform::getWorldScale() const {
	const Matrix4 world = getWorldMatrix();
	Vector3 result(world.columns[0].xyz().length(), world.columns[1].xyz().length(), world.columns[2].xyz().length());
	if (world.determinant() < 0.0f)
		result.x = -result.x;
	return result;
}

Vector3 Transform::forward() const {
	return (getWorldRotation() * Vector3::forward).normalized();
}

Vector3 Transform::right() const {
	return (getWorldRotation() * Vector3::right).normalized();
}

Vector3 Transform::up() const {
	return (getWorldRotation() * Vector3::up).normalized();
}

void Transform::translate(const Vector3& offset, Space space) {
	// Space::Self: kendi eksenleri dünyada nereye bakıyorsa o yöne, dünya birimiyle (Unity'deki gibi).
	const Vector3 worldOffset = space == Space::Self ? getWorldRotation() * offset : offset;
	const Entity owner = getOwner();
	if (!owner || !owner.getParent()) {
		position += worldOffset;
		return;
	}
	setWorldPosition(getWorldPosition() + worldOffset);
}

void Transform::rotate(const Vector3& axis, float degrees, Space space) {
	const Quaternion delta = Quaternion::angleAxis(degrees, axis);
	if (space == Space::Self)
		rotation = (rotation * delta).normalized();
	else
		setWorldRotation(delta * getWorldRotation());
}

void Transform::rotate(const Vector3& eulerDegrees, Space space) {
	const Quaternion delta = Quaternion::euler(eulerDegrees);
	if (space == Space::Self)
		rotation = (rotation * delta).normalized();
	else
		setWorldRotation(delta * getWorldRotation());
}

void Transform::lookAt(const Vector3& target, const Vector3& worldUp) {
	const Vector3 direction = target - getWorldPosition();
	if (direction.lengthSquared() < 1.0e-12f)
		return;
	setWorldRotation(Quaternion::lookRotation(direction, worldUp));
}

Vector3 Transform::transformPoint(const Vector3& localPoint) const {
	return getWorldMatrix().multiplyPoint(localPoint);
}

Vector3 Transform::inverseTransformPoint(const Vector3& worldPoint) const {
	return getWorldMatrix().inverse().multiplyPoint(worldPoint);
}

Vector3 Transform::transformDirection(const Vector3& localDirection) const {
	return getWorldRotation() * localDirection;
}

Vector3 Transform::inverseTransformDirection(const Vector3& worldDirection) const {
	return Quaternion::inverse(getWorldRotation()) * worldDirection;
}

Transform Transform::fromMatrix(const Matrix4& matrix) {
	const glm::mat4 m = toGlm(matrix);
	Transform transform;
	transform.position = fromGlm(glm::vec3(m[3]));
	glm::vec3 x(m[0]), y(m[1]), z(m[2]);
	glm::vec3 s(glm::length(x), glm::length(y), glm::length(z));
	// Ayna (negatif determinant): bir ekseni ters çevir ki dönüş saf dönüş kalsın.
	if (glm::dot(glm::cross(x, y), z) < 0.0f)
		s.x = -s.x;
	if (s.x != 0.0f) x /= s.x;
	if (s.y != 0.0f) y /= s.y;
	if (s.z != 0.0f) z /= s.z;
	transform.scale = fromGlm(s);
	transform.rotation = fromGlm(glm::normalize(glm::quat_cast(glm::mat3(x, y, z))));
	return transform;
}
