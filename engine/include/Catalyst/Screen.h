#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Vector2.h"

namespace Catalyst {
	// Oyun görüntüsünün boyutu (piksel): oyunda pencerenin, editörde Oyun görünümünün. Arayüz (Canvas) buna göre
	// ölçeklenir; Input::getMousePosition aynı koordinatlardadır (sol üst köşe (0, 0)).
	//
	//   const Vector2 center = Screen::getSize() * 0.5f;
	class CATALYST_API Screen {
	public:
		static int getWidth();
		static int getHeight();
		static Vector2 getSize();
	};
}
