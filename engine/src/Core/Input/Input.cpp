#include "Catalyst/Input.h"
#include "Catalyst/Screen.h"
#include "Core/Input/GameInput.h"
#include "Core/Input/InputActions.h"
#include "Core/Input/InputState.h"
#include "Math/MathInterop.h"

using namespace Catalyst;

namespace {
	struct Routing {
		bool enabled = true;
		glm::vec2 viewportOrigin{ 0.0f };
		glm::vec2 screenSize{ 1280.0f, 720.0f };	// biri ayarlayana kadar
	};

	Routing s_routing;

	const InputState& state() {
		return InputState::getGlobal();
	}
}

InputState& InputState::getGlobal() {
	static InputState instance;
	return instance;
}

void GameInput::setRouting(bool enabled, glm::vec2 viewportOrigin) {
	s_routing.enabled = enabled;
	s_routing.viewportOrigin = viewportOrigin;
}

bool GameInput::isEnabled() {
	return s_routing.enabled;
}

glm::vec2 GameInput::getViewportOrigin() {
	return s_routing.viewportOrigin;
}

void GameInput::setScreenSize(glm::vec2 size) {
	if (size.x >= 1.0f && size.y >= 1.0f)
		s_routing.screenSize = size;
}

glm::vec2 GameInput::getScreenSize() {
	return s_routing.screenSize;
}

int Screen::getWidth() { return static_cast<int>(s_routing.screenSize.x); }
int Screen::getHeight() { return static_cast<int>(s_routing.screenSize.y); }
Vector2 Screen::getSize() { return fromGlm(s_routing.screenSize); }

// --- Action'lar (InputActions her frame, yönlendirmeye göre günceller) ---

bool Input::isActionDown(std::string_view action) { return InputActions::isDown(action); }
bool Input::isActionHeld(std::string_view action) { return InputActions::isHeld(action); }
bool Input::isActionUp(std::string_view action) { return InputActions::isUp(action); }
float Input::getActionValue(std::string_view action) { return InputActions::getValue(action); }
Vector2 Input::getActionVector(std::string_view action) { return fromGlm(InputActions::getVector(action)); }

// --- Klavye ve fare: oyun girdi görmüyorsa (editörde Oyun görünümü odakta değil) bırakılmış sayılır ---

bool Input::isKeyDown(KeyCode key) { return s_routing.enabled && state().isKeyDown(key); }
bool Input::isKeyHeld(KeyCode key) { return s_routing.enabled && state().isKeyHeld(key); }
bool Input::isKeyUp(KeyCode key) { return s_routing.enabled && state().isKeyUp(key); }

bool Input::isMouseButtonDown(MouseCode button) { return s_routing.enabled && state().isMouseButtonDown(button); }
bool Input::isMouseButtonHeld(MouseCode button) { return s_routing.enabled && state().isMouseButtonHeld(button); }
bool Input::isMouseButtonUp(MouseCode button) { return s_routing.enabled && state().isMouseButtonUp(button); }

Vector2 Input::getMousePosition() { return fromGlm(state().getMousePosition() - s_routing.viewportOrigin); }
Vector2 Input::getMouseMovement() { return s_routing.enabled ? fromGlm(state().getMouseDelta()) : Vector2::zero; }
Vector2 Input::getMouseScroll() { return s_routing.enabled ? fromGlm(state().getMouseScroll()) : Vector2::zero; }

// --- Gamepad ---

bool Input::isGamepadConnected(int gamepad) { return state().isGamepadConnected(gamepad); }
bool Input::isGamepadButtonDown(GamepadButtonCode button, int gamepad) { return s_routing.enabled && state().isGamepadButtonDown(button, gamepad); }
bool Input::isGamepadButtonHeld(GamepadButtonCode button, int gamepad) { return s_routing.enabled && state().isGamepadButtonHeld(button, gamepad); }
bool Input::isGamepadButtonUp(GamepadButtonCode button, int gamepad) { return s_routing.enabled && state().isGamepadButtonUp(button, gamepad); }
float Input::getGamepadAxis(GamepadAxisCode axis, int gamepad) { return s_routing.enabled ? state().getGamepadAxis(axis, gamepad) : 0.0f; }
