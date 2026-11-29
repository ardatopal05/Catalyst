#include "Catalyst/Math/Matrix4.h"
#include "Math/MathInterop.h"

#include <glm/gtc/matrix_transform.hpp>

using namespace Catalyst;

Matrix4 Matrix4::translate(const Vector3& offset) {
	return fromGlm(glm::translate(glm::mat4(1.0f), toGlm(offset)));
}

Matrix4 Matrix4::rotate(const Quaternion& rotation) {
	return fromGlm(glm::mat4_cast(toGlm(rotation)));
}

Matrix4 Matrix4::scale(const Vector3& scale) {
	return fromGlm(glm::scale(glm::mat4(1.0f), toGlm(scale)));
}

Matrix4 Matrix4::trs(const Vector3& position, const Quaternion& rotation, const Vector3& scale) {
	glm::mat4 matrix = glm::mat4_cast(toGlm(rotation));
	matrix[0] *= scale.x;
	matrix[1] *= scale.y;
	matrix[2] *= scale.z;
	matrix[3] = glm::vec4(toGlm(position), 1.0f);
	return fromGlm(matrix);
}

Matrix4 Matrix4::inverse() const {
	return fromGlm(glm::inverse(toGlm(*this)));
}

Matrix4 Matrix4::transposed() const {
	return fromGlm(glm::transpose(toGlm(*this)));
}

float Matrix4::determinant() const {
	return glm::determinant(toGlm(*this));
}

Vector3 Matrix4::multiplyPoint(const Vector3& point) const {
	const glm::vec4 result = toGlm(*this) * glm::vec4(toGlm(point), 1.0f);
	return result.w != 0.0f && result.w != 1.0f ? fromGlm(glm::vec3(result) / result.w) : fromGlm(glm::vec3(result));
}

Vector3 Matrix4::multiplyVector(const Vector3& vector) const {
	return fromGlm(glm::mat3(toGlm(*this)) * toGlm(vector));
}

Matrix4 Matrix4::operator*(const Matrix4& other) const {
	return fromGlm(toGlm(*this) * toGlm(other));
}

Vector4 Matrix4::operator*(const Vector4& vector) const {
	return fromGlm(toGlm(*this) * toGlm(vector));
}
