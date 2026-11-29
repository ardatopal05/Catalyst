#include "Catalyst/Input.h"
#include "Core/Input/InputState.h"
#include "Math/MathInterop.h"

using namespace Catalyst;

InputState& InputState::getGlobal() {
	static InputState state;
	return state;
}

bool Input::isKeyDown(KeyCode key) { return InputState::getGlobal().isKeyDown(key); }
bool Input::isKeyHeld(KeyCode key) { return InputState::getGlobal().isKeyHeld(key); }
bool Input::isKeyUp(KeyCode key) { return InputState::getGlobal().isKeyUp(key); }

bool Input::isMouseButtonDown(MouseCode button) { return InputState::getGlobal().isMouseButtonDown(button); }
bool Input::isMouseButtonHeld(MouseCode button) { return InputState::getGlobal().isMouseButtonHeld(button); }
bool Input::isMouseButtonUp(MouseCode button) { return InputState::getGlobal().isMouseButtonUp(button); }

Vector2 Input::getMousePosition() { return fromGlm(InputState::getGlobal().getMousePosition()); }
Vector2 Input::getMouseMovement() { return fromGlm(InputState::getGlobal().getMouseDelta()); }
Vector2 Input::getMouseScroll() { return fromGlm(InputState::getGlobal().getMouseScroll()); }
