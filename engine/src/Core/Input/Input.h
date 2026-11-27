#pragma once
#include "Core/Base.h"
#include "Core/Input/InputState.h"

namespace Catalyst {
	// Oyun/uygulama kodunun kullandığı input sorgusu (Unity'deki GetKeyDown / GetKey / GetKeyUp karşılığı).
	// Application tarafından her frame olaylarla beslenir; GLFW'yi doğrudan sorgulamaz.
	class CATALYST_API Input {
	public:
		static bool isKeyDown(KeyCode key) { return s_state.isKeyDown(key); }
		static bool isKeyHeld(KeyCode key) { return s_state.isKeyHeld(key); }
		static bool isKeyUp(KeyCode key) { return s_state.isKeyUp(key); }

		static bool isMouseButtonDown(MouseCode button) { return s_state.isMouseButtonDown(button); }
		static bool isMouseButtonHeld(MouseCode button) { return s_state.isMouseButtonHeld(button); }
		static bool isMouseButtonUp(MouseCode button) { return s_state.isMouseButtonUp(button); }

		static glm::vec2 getMousePosition() { return s_state.getMousePosition(); }
		static glm::vec2 getMouseDelta() { return s_state.getMouseDelta(); }
		static glm::vec2 getMouseScroll() { return s_state.getMouseScroll(); }
	private:
		friend class Application;
		// TODO(Faz 7): editörde birden fazla input bağlamı (Game view / editör) olacak; şimdilik tek bağlam.
		static InputState s_state;
	};
}
