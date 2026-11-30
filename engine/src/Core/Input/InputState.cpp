#include "Core/Input/InputState.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

using namespace Catalyst;

void InputState::beginFrame() {
	m_keysPressedThisFrame.reset();
	m_keysReleasedThisFrame.reset();
	m_buttonsPressedThisFrame.reset();
	m_buttonsReleasedThisFrame.reset();
	m_mouseDelta = glm::vec2(0.0f);
	m_mouseScroll = glm::vec2(0.0f);
}

void InputState::onEvent(const Event& event) {
	switch (event.getEventType()) {
	case EventType::KeyPressed: {
		const auto& e = static_cast<const KeyPressedEvent&>(event);
		pressKey(e.getKeyCode(), e.isRepeat());
		break;
	}
	case EventType::KeyReleased:
		releaseKey(static_cast<const KeyReleasedEvent&>(event).getKeyCode());
		break;
	case EventType::MouseButtonPressed:
		pressMouseButton(static_cast<const MouseButtonPressedEvent&>(event).getMouseButton());
		break;
	case EventType::MouseButtonReleased:
		releaseMouseButton(static_cast<const MouseButtonReleasedEvent&>(event).getMouseButton());
		break;
	case EventType::MouseMoved: {
		const auto& e = static_cast<const MouseMovedEvent&>(event);
		moveMouse({ e.getX(), e.getY() });
		break;
	}
	case EventType::MouseScrolled: {
		const auto& e = static_cast<const MouseScrolledEvent&>(event);
		scrollMouse({ e.getXOffset(), e.getYOffset() });
		break;
	}
	default:
		break;
	}
}

void InputState::setGamepad(int index, bool connected, const GamepadButtons& buttons, const GamepadAxes& axes) {
	if (!isValidGamepad(index))
		return;
	Gamepad& gamepad = m_gamepads[static_cast<size_t>(index)];
	std::bitset<GamepadButton::Count> held;
	for (size_t button = 0; button < buttons.size(); ++button)
		held.set(button, connected && buttons[button]);
	gamepad.pressedThisFrame = held & ~gamepad.held;
	gamepad.releasedThisFrame = gamepad.held & ~held;
	gamepad.held = held;
	gamepad.axes = connected ? axes : GamepadAxes{};
	gamepad.connected = connected;
}

void InputState::releaseAll() {
	m_keysHeld.reset();
	m_buttonsHeld.reset();
}

void InputState::pressKey(KeyCode key, bool isRepeat) {
	if (!isValidKey(key))
		return;
	// İşletim sisteminin tekrar olayları "yeni basış" sayılmaz.
	if (!isRepeat && !m_keysHeld.test(key))
		m_keysPressedThisFrame.set(key);
	m_keysHeld.set(key);
}

void InputState::releaseKey(KeyCode key) {
	if (!isValidKey(key))
		return;
	if (m_keysHeld.test(key))
		m_keysReleasedThisFrame.set(key);
	m_keysHeld.reset(key);
}

void InputState::pressMouseButton(MouseCode button) {
	if (!isValidButton(button))
		return;
	if (!m_buttonsHeld.test(button))
		m_buttonsPressedThisFrame.set(button);
	m_buttonsHeld.set(button);
}

void InputState::releaseMouseButton(MouseCode button) {
	if (!isValidButton(button))
		return;
	if (m_buttonsHeld.test(button))
		m_buttonsReleasedThisFrame.set(button);
	m_buttonsHeld.reset(button);
}

void InputState::moveMouse(glm::vec2 position) {
	if (m_hasMousePosition)
		m_mouseDelta += position - m_mousePosition;
	m_mousePosition = position;
	m_hasMousePosition = true;
}

void InputState::scrollMouse(glm::vec2 offset) {
	m_mouseScroll += offset;
}
