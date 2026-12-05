#include "Renderer/RenderView.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"
#include "Renderer/RenderTarget.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

using namespace Catalyst;

namespace {
	// Camera::getProjectionMatrix'teki sınırlar.
	struct ClampedCamera {
		float aspect, nearPlane, farPlane, halfHeight, fieldOfView;
	};

	ClampedCamera clampCamera(const Camera& camera, float aspectRatio) {
		ClampedCamera result;
		result.aspect = aspectRatio > 0.0f ? aspectRatio : 1.0f;
		result.nearPlane = std::max(camera.nearClip, 1.0e-4f);
		result.farPlane = std::max(camera.farClip, result.nearPlane + 1.0e-3f);
		result.halfHeight = std::max(camera.orthographicSize, 1.0e-4f);
		result.fieldOfView = glm::radians(std::clamp(camera.fieldOfView, 1.0f, 179.0f));
		return result;
	}
}

glm::mat4 Catalyst::makeViewMatrix(const glm::vec3& position, const glm::quat& rotation) {
	// R^T * T(-p)
	const glm::mat3 rotationT = glm::transpose(glm::mat3_cast(rotation));
	glm::mat4 view(rotationT);
	view[3] = glm::vec4(-(rotationT * position), 1.0f);
	return view;
}

glm::mat4 Catalyst::makeReverseZProjection(const Camera& camera, float aspectRatio) {
	// Yakın ve uzak yer değiştirerek doğrudan kurulur (standart matrisi sonradan çevirmek hassasiyet kaybettirir).
	const ClampedCamera c = clampCamera(camera, aspectRatio);
	if (camera.projection == ProjectionType::Orthographic) {
		const float halfWidth = c.halfHeight * c.aspect;
		return glm::orthoRH_ZO(-halfWidth, halfWidth, -c.halfHeight, c.halfHeight, c.farPlane, c.nearPlane);
	}
	return glm::perspectiveRH_ZO(c.fieldOfView, c.aspect, c.farPlane, c.nearPlane);
}

RenderView RenderView::create(uint32_t width, uint32_t height, const Camera& camera, const glm::vec3& position, const glm::quat& rotation) {
	RenderView result;
	result.width = width;
	result.height = height;
	const float aspect = result.getAspectRatio();
	const ClampedCamera clamped = clampCamera(camera, aspect);
	result.view = makeViewMatrix(position, rotation);
	result.projection = toGlm(camera.getProjectionMatrix(aspect));
	result.gpuProjection = makeReverseZProjection(camera, aspect);
	result.nearPlane = clamped.nearPlane;
	result.farPlane = clamped.farPlane;
	result.orthographic = camera.projection == ProjectionType::Orthographic;
	result.cameraPosition = position;
	result.backgroundColor = camera.backgroundColor;
	return result;
}

RenderView RenderView::create(uint32_t width, uint32_t height, const Camera& camera, const Transform& transform) {
	return create(width, height, camera, toGlm(transform.getWorldPosition()), toGlm(transform.getWorldRotation()));
}

RenderView RenderView::fromEntity(uint32_t width, uint32_t height, Entity camera) {
	const Camera* settings = camera ? camera.getComponent<Camera>() : nullptr;
	const Camera defaults;
	if (!camera)
		return create(width, height, defaults, Transform());
	return create(width, height, settings ? *settings : defaults, camera.getTransform());
}

RenderView RenderView::create(const RenderTarget& output, const Camera& camera, const glm::vec3& position, const glm::quat& rotation) {
	RenderView result = create(output.getWidth(), output.getHeight(), camera, position, rotation);
	result.output = output.getColor();
	return result;
}

RenderView RenderView::create(const RenderTarget& output, const Camera& camera, const Transform& transform) {
	RenderView result = create(output.getWidth(), output.getHeight(), camera, transform);
	result.output = output.getColor();
	return result;
}

RenderView RenderView::fromEntity(const RenderTarget& output, Entity camera) {
	RenderView result = fromEntity(output.getWidth(), output.getHeight(), camera);
	result.output = output.getColor();
	return result;
}
