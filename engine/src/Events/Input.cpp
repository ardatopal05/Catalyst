#include "Events/Input.h"
#include "Core/CatalystApplication.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

using namespace Catalyst;

bool Input::isKeyPressed(KeyCode keycode) {
	auto window = CatalystApplication::get().getWindow().getWindowPointer();
	auto state = glfwGetKey(window, static_cast<int>(keycode));
	return state == GLFW_PRESS || state == GLFW_REPEAT;
}

bool Input::isMouseButtonPressed(MouseCode button) {
	auto window = CatalystApplication::get().getWindow().getWindowPointer();
	auto state = glfwGetMouseButton(window, static_cast<int>(button));
	return state == GLFW_PRESS;
}

std::pair<float, float> Input::getMousePosition() {
	auto window = CatalystApplication::get().getWindow().getWindowPointer();
	double xpos, ypos;
	glfwGetCursorPos(window, &xpos, &ypos);
	return { (float)xpos, (float)ypos };
}

float Input::getMouseX() { return getMousePosition().first; }
float Input::getMouseY() { return getMousePosition().second; }