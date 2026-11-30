#include "Panels/LightingPanel.h"
#include "Commands/SceneCommands.h"
#include "EditorContext.h"
#include "Inspector/FieldDrawer.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

using namespace Catalyst;
using namespace Catalyst::Editor;

void LightingPanel::onImGuiRender(EditorContext& context) {
	if (!open)
		return;
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	Scene& scene = context.getActiveScene();
	ImGui::SeparatorText("Ortam ışığı");
	const Environment before = scene.getEnvironment();
	EditResult result;
	if (Gui::beginProperties("##environment")) {
		Environment& environment = scene.getEnvironment();
		Gui::property("Renk", "Hiçbir ışığın doğrudan görmediği yüzeylerin aldığı ışık");
		result.track(ImGui::ColorEdit3("##ambientColor", &environment.ambientColor.r, ImGuiColorEditFlags_Float));
		Gui::property("Yoğunluk");
		result.track(ImGui::DragFloat("##ambientIntensity", &environment.ambientIntensity, 0.01f, 0.0f, 8.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
		Gui::endProperties();
	}
	if (context.isEditing()) {
		if (result.activated)
			m_pending = before;
		if (result.committed) {
			const Environment start = m_pending.value_or(before);
			m_pending.reset();
			context.execute(std::make_unique<EnvironmentCommand>(start, scene.getEnvironment()));
		}
	}

	if (context.renderer) {
		ImGui::SeparatorText("Görünümler");
		SceneRenderSettings& settings = context.renderer->getSettings();
		if (Gui::beginProperties("##render")) {
			Gui::property("Pozlama", "HDR görüntünün ekrana aktarılırken çarpıldığı değer");
			ImGui::DragFloat("##exposure", &settings.exposure, 0.01f, 0.05f, 16.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			Gui::property("Tel kafes");
			ImGui::Checkbox("##wireframe", &settings.wireframe);
			Gui::property("Frustum culling", "Kameranın görmediği nesneler çizilmez");
			ImGui::Checkbox("##culling", &settings.frustumCulling);
			Gui::property("Debug çizimleri", "Sahne görünümündeki ızgara, ışık ve seçim çizgileri");
			ImGui::Checkbox("##debugDraw", &settings.debugDraw);
			Gui::endProperties();
		}
		const SceneRenderStats& stats = context.renderer->getLastStats();
		ImGui::TextDisabled("Son görünüm: %u çizim, %u renderer, %u kırpıldı, %u ışık", stats.drawCalls, stats.renderers, stats.culled, stats.lights);
	}
	ImGui::End();
}
