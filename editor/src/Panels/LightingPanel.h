#pragma once
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <optional>

namespace Catalyst::Editor {
	// Sahnenin ortam ışığı (undo'lu) ve görünümlerin çizim ayarları (pozlama, tel kafes, frustum culling).
	class LightingPanel final : public Panel {
	public:
		LightingPanel() : Panel("Lighting", "Işıklandırma", ICON_FA_SUN) {}
		void onImGuiRender(EditorContext& context) override;
	private:
		std::optional<Environment> m_pending;	// düzenleme başladığındaki ortam (bitince komut)
	};
}
