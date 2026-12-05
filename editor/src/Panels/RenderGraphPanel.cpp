#include "Panels/RenderGraphPanel.h"
#include "EditorContext.h"

#include <imgui/imgui.h>

using namespace Catalyst;
using namespace Catalyst::Editor;

void RenderGraphPanel::onImGuiRender(EditorContext& context) {
	if (!open) {
		// Kapalıyken debug görünümleri de kapanır (görünümler normal çizilsin).
		context.debugTextures.clear();
		return;
	}
	if (ImGui::Begin(getTitle(), &open) && context.renderer)
		m_content.draw(*context.renderer, Application::get().getGraphicsDevice(), context.debugTextures);
	ImGui::End();
}
