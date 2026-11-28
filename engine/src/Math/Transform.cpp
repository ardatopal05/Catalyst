#include "Math/Transform.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace Catalyst;

glm::mat4 Transform::toMatrix() const {
	glm::mat4 matrix = glm::mat4_cast(rotation);
	matrix[0] *= scale.x;
	matrix[1] *= scale.y;
	matrix[2] *= scale.z;
	matrix[3] = glm::vec4(position, 1.0f);
	return matrix;
}

void Transform::setEulerDegrees(const glm::vec3& degrees) {
	const glm::vec3 radians = glm::radians(degrees);
	rotation = glm::angleAxis(radians.y, glm::vec3(0.0f, 1.0f, 0.0f))
		* glm::angleAxis(radians.x, glm::vec3(1.0f, 0.0f, 0.0f))
		* glm::angleAxis(radians.z, glm::vec3(0.0f, 0.0f, 1.0f));
}

glm::vec3 Transform::getEulerDegrees() const {
	// R = Ry(yaw) * Rx(pitch) * Rz(roll) matrisinden açıların geri çıkarılması.
	const glm::mat3 m = glm::mat3_cast(rotation);
	// m[sütun][satır]
	const float sinPitch = glm::clamp(-m[2][1], -1.0f, 1.0f);
	const float pitch = std::asin(sinPitch);
	float yaw = 0.0f, roll = 0.0f;
	if (std::abs(sinPitch) < 0.9999f) {
		yaw = std::atan2(m[2][0], m[2][2]);
		roll = std::atan2(m[0][1], m[1][1]);
	}
	else {
		// Gimbal lock: roll'u sıfır kabul et, kalan dönüşü yaw'a yükle.
		yaw = std::atan2(-m[0][2], m[0][0]);
	}
	return glm::degrees(glm::vec3(pitch, yaw, roll));
}

void Transform::lookAt(const glm::vec3& target, const glm::vec3& worldUp) {
	const glm::vec3 direction = target - position;
	if (glm::dot(direction, direction) < 1.0e-12f)
		return;
	glm::vec3 up = worldUp;
	if (std::abs(glm::dot(glm::normalize(direction), glm::normalize(worldUp))) > 0.9999f)
		up = { 0.0f, 0.0f, 1.0f };	// bakış yönü yukarıya paralel
	rotation = glm::quatLookAtRH(glm::normalize(direction), up);
}

Transform Transform::fromMatrix(const glm::mat4& matrix) {
	Transform transform;
	transform.position = glm::vec3(matrix[3]);
	glm::vec3 x(matrix[0]), y(matrix[1]), z(matrix[2]);
	transform.scale = { glm::length(x), glm::length(y), glm::length(z) };
	// Ayna (negatif determinant): bir ekseni ters çevir ki dönüş saf dönüş kalsın.
	if (glm::dot(glm::cross(x, y), z) < 0.0f)
		transform.scale.x = -transform.scale.x;
	if (transform.scale.x != 0.0f) x /= transform.scale.x;
	if (transform.scale.y != 0.0f) y /= transform.scale.y;
	if (transform.scale.z != 0.0f) z /= transform.scale.z;
	transform.rotation = glm::normalize(glm::quat_cast(glm::mat3(x, y, z)));
	return transform;
}
