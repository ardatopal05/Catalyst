#pragma once
#include "Core/Base.h"

#include <glm/vec2.hpp>

namespace Catalyst {
	// Oyun kodunun gördüğü girdinin yönlendirmesi (Input:: ve action'lar; roadmap 9.2). Oyunda (sandbox, ileride oyunun
	// kendisi) pencerenin tamamıdır. Editörde Oyun görünümü her frame ayarlar: yalnızca Play'deyken ve görünüm odaktayken
	// açık; fare konumu görünümün sol üst köşesine göre. Editörün kendisi (sahne kamerası) ham girdiyi okur
	// (InputState::getGlobal()), bundan etkilenmez.
	class CATALYST_API GameInput {
	public:
		static void setRouting(bool enabled, glm::vec2 viewportOrigin = glm::vec2(0.0f));
		static bool isEnabled();
		static glm::vec2 getViewportOrigin();
		// Oyun görüntüsünün boyutu (Screen::getSize). Oyunda pencere, editörde Oyun görünümü her frame ayarlar.
		static void setScreenSize(glm::vec2 size);
		static glm::vec2 getScreenSize();
	};
}
