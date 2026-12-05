#pragma once
#include "Panels/Panel.h"

#include <Catalyst.h>
#include "UI/DebugPanels.h"

namespace Catalyst::Editor {
	// Görünümlerin render graph'ları: pass'ler ve GPU süreleri, ara texture'lar ve debug görünümleri (Sahne ya da Oyun
	// görünümünde son görüntü yerine derinlik, normaller...). Varsayılan olarak kapalı; Pencere menüsünden açılır.
	class RenderGraphPanel final : public Panel {
	public:
		RenderGraphPanel() : Panel("RenderGraph", "Render Grafiği", ICON_FA_DIAGRAM_PROJECT) { open = false; }
		void onImGuiRender(EditorContext& context) override;
	private:
		UI::RenderGraphPanel m_content;
	};
}
