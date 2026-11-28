#include "Renderer/Camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

using namespace Catalyst;

glm::mat4 Camera::getProjectionMatrix(float aspectRatio) const {
	const float aspect = aspectRatio > 0.0f ? aspectRatio : 1.0f;
	const float nearPlane = std::max(nearClip, 1.0e-4f);
	const float farPlane = std::max(farClip, nearPlane + 1.0e-3f);
	if (projection == ProjectionType::Orthographic) {
		const float halfHeight = orthographicSize;
		const float halfWidth = halfHeight * aspect;
		return glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, nearPlane, farPlane);
	}
	return glm::perspective(glm::radians(std::clamp(fieldOfView, 1.0f, 179.0f)), aspect, nearPlane, farPlane);
}

glm::mat4 Camera::getViewMatrix(const Transform& transform) {
	// Kameranın dünya matrisinin (ölçeksiz) tersi: R^T * T(-p).
	const glm::mat3 rotationT = glm::transpose(glm::mat3_cast(transform.rotation));
	glm::mat4 view(rotationT);
	view[3] = glm::vec4(-(rotationT * transform.position), 1.0f);
	return view;
}
