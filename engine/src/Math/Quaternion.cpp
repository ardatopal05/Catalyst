#include "Catalyst/Math/Quaternion.h"
#include "Math/MathInterop.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

Quaternion Quaternion::angleAxis(float degrees, const Vector3& axis) {
	const Vector3 n = axis.normalized();
	if (n.lengthSquared() == 0.0f)
		return identity;
	return fromGlm(glm::angleAxis(glm::radians(degrees), toGlm(n)));
}

Quaternion Quaternion::euler(float xDegrees, float yDegrees, float zDegrees) {
	// R = Ry(yaw) * Rx(pitch) * Rz(roll): vektöre önce z, sonra x, sonra y uygulanır.
	const glm::quat rotation = glm::angleAxis(glm::radians(yDegrees), glm::vec3(0.0f, 1.0f, 0.0f))
		* glm::angleAxis(glm::radians(xDegrees), glm::vec3(1.0f, 0.0f, 0.0f))
		* glm::angleAxis(glm::radians(zDegrees), glm::vec3(0.0f, 0.0f, 1.0f));
	return fromGlm(rotation);
}

Vector3 Quaternion::getEulerAngles() const {
	// R = Ry(yaw) * Rx(pitch) * Rz(roll) matrisinden açıların geri çıkarılması. m[sütun][satır].
	const glm::mat3 m = glm::mat3_cast(toGlm(*this));
	const float sinPitch = glm::clamp(-m[2][1], -1.0f, 1.0f);
	const float pitch = std::asin(sinPitch);
	float yaw = 0.0f, roll = 0.0f;
	if (std::abs(sinPitch) < 0.9999f) {
		yaw = std::atan2(m[2][0], m[2][2]);
		roll = std::atan2(m[0][1], m[1][1]);
	}
	else {
		// Gimbal lock: roll sıfır kabul edilir, kalan dönüş yaw'a yüklenir.
		yaw = std::atan2(-m[0][2], m[0][0]);
	}
	return fromGlm(glm::degrees(glm::vec3(pitch, yaw, roll)));
}

Quaternion Quaternion::lookRotation(const Vector3& forward, const Vector3& up) {
	const Vector3 direction = forward.normalized();
	if (direction.lengthSquared() == 0.0f)
		return identity;
	Vector3 upVector = up.normalized();
	// Bakış yönü yukarıya paralelse başka bir yukarı seçilir (dönüş tanımsız kalmasın).
	if (upVector.lengthSquared() == 0.0f || std::abs(Vector3::dot(direction, upVector)) > 0.9999f)
		upVector = std::abs(direction.z) < 0.9f ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(1.0f, 0.0f, 0.0f);
	return fromGlm(glm::quatLookAtRH(toGlm(direction), toGlm(upVector)));
}

Quaternion Quaternion::fromToRotation(const Vector3& from, const Vector3& to) {
	const Vector3 a = from.normalized(), b = to.normalized();
	if (a.lengthSquared() == 0.0f || b.lengthSquared() == 0.0f)
		return identity;
	const float d = Vector3::dot(a, b);
	if (d >= 1.0f - 1.0e-6f)
		return identity;
	if (d <= -1.0f + 1.0e-6f) {
		// Ters yönler: a'ya dik herhangi bir eksen etrafında 180 derece.
		Vector3 axis = Vector3::cross(Vector3::right, a);
		if (axis.lengthSquared() < 1.0e-6f)
			axis = Vector3::cross(Vector3::up, a);
		return angleAxis(180.0f, axis);
	}
	const Vector3 c = Vector3::cross(a, b);
	const float s = std::sqrt((1.0f + d) * 2.0f);
	const float inverseS = 1.0f / s;
	return Quaternion(c.x * inverseS, c.y * inverseS, c.z * inverseS, s * 0.5f).normalized();
}

Quaternion Quaternion::slerp(const Quaternion& a, const Quaternion& b, float t) {
	return fromGlm(glm::slerp(toGlm(a), toGlm(b), Mathf::clamp01(t)));
}

Quaternion Quaternion::rotateTowards(const Quaternion& from, const Quaternion& to, float maxDegrees) {
	const float total = angle(from, to);
	if (total <= maxDegrees || total < 1.0e-4f)
		return to;
	return slerp(from, to, maxDegrees / total);
}

Quaternion Quaternion::inverse(const Quaternion& rotation) {
	return fromGlm(glm::inverse(toGlm(rotation)));
}

float Quaternion::angle(const Quaternion& a, const Quaternion& b) {
	const float d = std::min(std::abs(dot(a.normalized(), b.normalized())), 1.0f);
	return glm::degrees(2.0f * std::acos(d));
}

Quaternion Quaternion::normalized() const {
	const float length = std::sqrt(dot(*this, *this));
	if (length < 1.0e-12f)
		return identity;
	return { x / length, y / length, z / length, w / length };
}
