#pragma once
#include "Events/ButtonCodes.h"
#include <utility>

namespace Catalyst {
	class Input {
	public:
		static bool isKeyPressed(KeyCode keycode);
		static bool isMouseButtonPressed(MouseCode button);
		static std::pair<float, float> getMousePosition();
		static float getMouseX();
		static float getMouseY();
	};
}