#include "Renderer/FlyCamera.h"
#include "Core/Application.h"
#include "Core/Input/Input.h"
#include "Platform/Window.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

void FlyCamera::applyRotation() {
	transform.rotation = glm::angleAxis(glm::radians(m_yaw), glm::vec3(0.0f, 1.0f, 0.0f))
		* glm::angleAxis(glm::radians(m_pitch), glm::vec3(1.0f, 0.0f, 0.0f));
}

void FlyCamera::lookAt(const glm::vec3& position, const glm::vec3& target) {
	transform.position = position;
	const glm::vec3 direction = target - position;
	const float length = glm::length(direction);
	if (length < 1.0e-6f)
		return;
	const glm::vec3 d = direction / length;
	m_pitch = glm::degrees(std::asin(std::clamp(d.y, -1.0f, 1.0f)));
	m_yaw = glm::degrees(std::atan2(-d.x, -d.z));
	m_pitch = std::clamp(m_pitch, -89.0f, 89.0f);
	applyRotation();
}

bool FlyCamera::update(float deltaTime, bool inputEnabled) {
	Window& window = Application::get().getWindow();

	if (!m_controlling && inputEnabled && Input::isMouseButtonDown(Mouse::ButtonRight)) {
		m_controlling = true;
		// Kilitlenen imlecin sanal konumu işletim sistemindeki gerçek konumdan başlar; bu frame'in ve ilk kilitli
		// frame'in farkı sıçrama olabilir (ör. imleç başka yerdeyken), ikisi de atlanır.
		m_skipDeltaFrames = 2;
		window.setCursorMode(CursorMode::Locked);
	}
	if (m_controlling && !Input::isMouseButtonHeld(Mouse::ButtonRight)) {
		m_controlling = false;
		window.setCursorMode(CursorMode::Normal);
	}
	if (!m_controlling)
		return false;

	bool moved = false;
	const glm::vec2 mouseDelta = m_skipDeltaFrames > 0 ? glm::vec2(0.0f) : Input::getMouseDelta();
	if (m_skipDeltaFrames > 0)
		--m_skipDeltaFrames;
	if (mouseDelta.x != 0.0f || mouseDelta.y != 0.0f) {
		m_yaw -= mouseDelta.x * lookSensitivity;
		m_pitch = std::clamp(m_pitch - mouseDelta.y * lookSensitivity, -89.0f, 89.0f);
		m_yaw = std::fmod(m_yaw, 360.0f);
		applyRotation();
		moved = true;
	}

	const float scroll = Input::getMouseScroll().y;
	if (scroll != 0.0f)
		moveSpeed = std::clamp(moveSpeed * std::pow(1.2f, scroll), 0.1f, 500.0f);

	glm::vec3 direction(0.0f);
	if (Input::isKeyHeld(Key::W)) direction += transform.forward();
	if (Input::isKeyHeld(Key::S)) direction -= transform.forward();
	if (Input::isKeyHeld(Key::D)) direction += transform.right();
	if (Input::isKeyHeld(Key::A)) direction -= transform.right();
	if (Input::isKeyHeld(Key::E)) direction += glm::vec3(0.0f, 1.0f, 0.0f);
	if (Input::isKeyHeld(Key::Q)) direction -= glm::vec3(0.0f, 1.0f, 0.0f);
	if (glm::dot(direction, direction) > 0.0f) {
		const bool fast = Input::isKeyHeld(Key::LeftShift) || Input::isKeyHeld(Key::RightShift);
		transform.position += glm::normalize(direction) * moveSpeed * (fast ? fastMultiplier : 1.0f) * deltaTime;
		moved = true;
	}
	return moved;
}
