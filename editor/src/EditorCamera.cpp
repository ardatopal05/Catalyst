#include "EditorCamera.h"
#include "Core/Input/InputState.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>

using namespace Catalyst;
using namespace Catalyst::Editor;

EditorCamera::EditorCamera() {
	settings.fieldOfView = 60.0f;
	settings.nearClip = 0.05f;
	settings.farClip = 2000.0f;
	lookAt({ 6.0f, 4.5f, 8.0f }, { 0.0f, 0.5f, 0.0f });
}

Vector3 EditorCamera::forward() const {
	return m_transform.rotation * Vector3::forward;
}

void EditorCamera::applyRotation() {
	m_transform.rotation = Quaternion::angleAxis(m_yaw, Vector3::up) * Quaternion::angleAxis(m_pitch, Vector3::right);
}

void EditorCamera::lookAt(const Vector3& position, const Vector3& target) {
	const Vector3 direction = target - position;
	const float length = direction.length();
	if (length < 1.0e-5f)
		return;
	const Vector3 d = direction / length;
	m_pitch = std::clamp(Mathf::Rad2Deg * (std::asin(std::clamp(d.y, -1.0f, 1.0f))), -89.0f, 89.0f);
	m_yaw = Mathf::Rad2Deg * (std::atan2(-d.x, -d.z));
	applyRotation();
	m_transform.position = position;
	m_pivot = target;
	m_distance = length;
	m_animating = false;
}

void EditorCamera::focus(const Vector3& center, float radius) {
	// Görüş açısına göre kürenin sığacağı uzaklık.
	const float halfFov = Mathf::Deg2Rad * (std::max(settings.fieldOfView, 10.0f) * 0.5f);
	m_targetDistance = std::max(radius, 0.1f) / std::sin(halfFov) * 1.1f;
	m_targetPivot = center;
	m_animating = true;
}

void EditorCamera::setMode(Mode mode) {
	if (m_mode == mode)
		return;
	Window& window = Application::get().getWindow();
	const bool locked = mode == Mode::Fly || mode == Mode::Orbit;
	window.setCursorMode(locked ? CursorMode::Locked : CursorMode::Normal);
	// Kilitlenen imlecin ilk iki frame'deki farkı sıçrama olabilir: atlanır.
	if (locked)
		m_skipFrames = 2;
	m_mode = mode;
}

bool EditorCamera::update(float deltaTime, bool hovered) {
	// Editörün kendi girdisi (ham): oyunun girdisi (Input::) yalnızca Play'de Oyun görünümüne yönlendirilir.
	const InputState& input = InputState::getGlobal();
	const bool alt = input.isKeyHeld(Key::LeftAlt) || input.isKeyHeld(Key::RightAlt);
	// Bir hareket ancak fare görünümün üstündeyken başlar; başladıysa tuş bırakılana kadar sürer.
	if (m_mode == Mode::None && hovered) {
		if (input.isMouseButtonDown(Mouse::ButtonRight))
			setMode(Mode::Fly);
		else if (alt && input.isMouseButtonDown(Mouse::ButtonLeft))
			setMode(Mode::Orbit);
		else if (input.isMouseButtonDown(Mouse::ButtonMiddle))
			setMode(Mode::Pan);
	}
	if ((m_mode == Mode::Fly && !input.isMouseButtonHeld(Mouse::ButtonRight))
		|| (m_mode == Mode::Orbit && !input.isMouseButtonHeld(Mouse::ButtonLeft))
		|| (m_mode == Mode::Pan && !input.isMouseButtonHeld(Mouse::ButtonMiddle)))
		setMode(Mode::None);

	Vector2 mouse(input.getMouseDelta().x, input.getMouseDelta().y);
	if (m_skipFrames > 0) {
		--m_skipFrames;
		mouse = Vector2(0.0f, 0.0f);
	}
	const Vector2 scroll(input.getMouseScroll().x, input.getMouseScroll().y);
	bool moved = false;

	switch (m_mode) {
	case Mode::Fly: {
		m_animating = false;
		if (mouse.x != 0.0f || mouse.y != 0.0f) {
			m_yaw = std::fmod(m_yaw - mouse.x * 0.12f, 360.0f);
			m_pitch = std::clamp(m_pitch - mouse.y * 0.12f, -89.0f, 89.0f);
			applyRotation();
			moved = true;
		}
		if (scroll.y != 0.0f)
			moveSpeed = std::clamp(moveSpeed * std::pow(1.2f, scroll.y), 0.1f, 500.0f);
		Vector3 direction;
		if (input.isKeyHeld(Key::W)) direction += forward();
		if (input.isKeyHeld(Key::S)) direction -= forward();
		if (input.isKeyHeld(Key::D)) direction += m_transform.rotation * Vector3::right;
		if (input.isKeyHeld(Key::A)) direction -= m_transform.rotation * Vector3::right;
		if (input.isKeyHeld(Key::E)) direction += Vector3::up;
		if (input.isKeyHeld(Key::Q)) direction -= Vector3::up;
		if (direction.lengthSquared() > 0.0f) {
			const bool fast = input.isKeyHeld(Key::LeftShift) || input.isKeyHeld(Key::RightShift);
			m_transform.position += direction.normalized() * moveSpeed * (fast ? 4.0f : 1.0f) * deltaTime;
			moved = true;
		}
		// Pivot kameranın önünde kalır (sonraki orbit ona göre).
		m_pivot = m_transform.position + forward() * m_distance;
		return moved;
	}
	case Mode::Orbit:
		m_animating = false;
		if (mouse.x != 0.0f || mouse.y != 0.0f) {
			m_yaw = std::fmod(m_yaw - mouse.x * 0.25f, 360.0f);
			m_pitch = std::clamp(m_pitch - mouse.y * 0.25f, -89.0f, 89.0f);
			applyRotation();
			moved = true;
		}
		break;
	case Mode::Pan:
		if (mouse.x != 0.0f || mouse.y != 0.0f) {
			m_animating = false;
			// Pivot'un uzaklığına göre: ekrandaki bir piksel dünyada ne kadar ediyorsa o kadar.
			const float scale = m_distance * 0.0015f;
			const Vector3 offset = (m_transform.rotation * Vector3::right) * (-mouse.x * scale) + (m_transform.rotation * Vector3::up) * (mouse.y * scale);
			m_pivot += offset;
			moved = true;
		}
		break;
	case Mode::None:
		if (hovered && scroll.y != 0.0f && !ImGui::GetIO().KeyCtrl) {
			m_animating = false;
			m_distance = std::clamp(m_distance * std::pow(0.85f, scroll.y), 0.05f, 5000.0f);
			moved = true;
		}
		break;
	}

	if (m_animating) {
		const float t = 1.0f - std::exp(-deltaTime * 14.0f);
		m_pivot = Vector3::lerp(m_pivot, m_targetPivot, t);
		m_distance = Mathf::lerp(m_distance, m_targetDistance, t);
		if ((m_pivot - m_targetPivot).length() < 1.0e-3f && std::abs(m_distance - m_targetDistance) < 1.0e-3f)
			m_animating = false;
		moved = true;
	}
	m_transform.position = m_pivot - forward() * m_distance;
	return moved;
}
