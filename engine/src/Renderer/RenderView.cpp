#include "Renderer/RenderView.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"
#include "Renderer/RenderTarget.h"

using namespace Catalyst;

glm::mat4 Catalyst::makeViewMatrix(const glm::vec3& position, const glm::quat& rotation) {
	// R^T * T(-p)
	const glm::mat3 rotationT = glm::transpose(glm::mat3_cast(rotation));
	glm::mat4 view(rotationT);
	view[3] = glm::vec4(-(rotationT * position), 1.0f);
	return view;
}

RenderView RenderView::create(const RenderTarget& target, const Camera& camera, const glm::vec3& position, const glm::quat& rotation) {
	RenderView result;
	result.target = &target;
	result.view = makeViewMatrix(position, rotation);
	result.projection = toGlm(camera.getProjectionMatrix(target.getAspectRatio()));
	result.cameraPosition = position;
	result.backgroundColor = camera.backgroundColor;
	return result;
}

RenderView RenderView::create(const RenderTarget& target, const Camera& camera, const Transform& transform) {
	return create(target, camera, toGlm(transform.getWorldPosition()), toGlm(transform.getWorldRotation()));
}

RenderView RenderView::fromEntity(const RenderTarget& target, Entity camera) {
	const Camera* settings = camera ? camera.getComponent<Camera>() : nullptr;
	const Camera defaults;
	if (!camera)
		return create(target, defaults, Transform());
	return create(target, settings ? *settings : defaults, camera.getTransform());
}
