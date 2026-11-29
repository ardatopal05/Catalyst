#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/MouseCodes.h"

namespace Catalyst {
	// Klavye ve fare (Unity'deki Input.GetKeyDown / GetKey / GetKeyUp karşılığı):
	//   isKeyDown: bu frame'de basıldı, isKeyHeld: basılı tutuluyor, isKeyUp: bu frame'de bırakıldı.
	// Örnek: if (Input::isKeyDown(Key::Space)) zipla();
	class CATALYST_API Input {
	public:
		static bool isKeyDown(KeyCode key);
		static bool isKeyHeld(KeyCode key);
		static bool isKeyUp(KeyCode key);

		static bool isMouseButtonDown(MouseCode button);
		static bool isMouseButtonHeld(MouseCode button);
		static bool isMouseButtonUp(MouseCode button);

		// Pencerenin sol üst köşesine göre, piksel.
		static Vector2 getMousePosition();
		// Bu frame'deki fare hareketi (piksel).
		static Vector2 getMouseMovement();
		// Bu frame'deki tekerlek hareketi (y: dikey tekerlek).
		static Vector2 getMouseScroll();
	};
}
