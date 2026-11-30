#include "Catalyst/Scene/Camera.h"
#include "Math/MathInterop.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

using namespace Catalyst;

Matrix4 Camera::getProjectionMatrix(float aspectRatio) const {
	// Sağ el, derinlik 0..1 (yakın düzlem 0, uzak düzlem 1; bkz. GLM_FORCE_DEPTH_ZERO_TO_ONE).
	const float aspect = aspectRatio > 0.0f ? aspectRatio : 1.0f;
	const float nearPlane = std::max(nearClip, 1.0e-4f);
	const float farPlane = std::max(farClip, nearPlane + 1.0e-3f);
	if (projection == ProjectionType::Orthographic) {
		const float halfHeight = std::max(orthographicSize, 1.0e-4f);	// negatif görüntüyü ters çevirir, sıfır bozar
		const float halfWidth = halfHeight * aspect;
		return fromGlm(glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, nearPlane, farPlane));
	}
	return fromGlm(glm::perspective(glm::radians(std::clamp(fieldOfView, 1.0f, 179.0f)), aspect, nearPlane, farPlane));
}
