#include "Panels/LightingPanel.h"
#include "Commands/SceneCommands.h"
#include "EditorContext.h"
#include "Inspector/FieldDrawer.h"
#include "Asset/AssetTypes.h"
#include "Renderer/SceneRenderer.h"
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
	const Environment before = scene.getEnvironment();
	EditResult result;
	ImGui::SeparatorText("Gökyüzü");
	if (Gui::beginProperties("##sky")) {
		Environment& environment = scene.getEnvironment();
		Gui::property("Gökyüzü", "Renk: düz arka plan (kameranın rengi) ve tek renk ortam ışığı.\n"
			"Atmosfer: gerçekçi gökyüzü. Rengi güneşin (sahnedeki ilk Directional ışık) yüksekliğine göre kendiliğinden\n"
			"değişir: öğlen mavi, gün batımında turuncu.\n"
			"HDR görüntü: 360 derece panorama (.hdr).\n"
			"Atmosfer ve HDR görüntüde nesneler gökyüzünün ışığıyla aydınlanır ve onu yansıtır.");
		int sky = static_cast<int>(environment.sky);
		result.track(ImGui::Combo("##sky", &sky, "Renk\0Atmosfer\0HDR görüntü\0"));
		environment.sky = static_cast<SkyMode>(sky);
		if (environment.sky == SkyMode::Atmosphere) {
			Gui::property("Pus", "Havadaki toz ve nem: 0 çok berrak, 1 açık bir gün, büyük değerler puslu.\n"
				"Pus güneşin etrafındaki parlamayı ve ufuktaki beyazlığı artırır.");
			result.track(ImGui::DragFloat("##haze", &environment.atmosphereHaze, 0.02f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
			Gui::property("Güneşin boyutu", "Gökyüzündeki güneş diskinin çapı (derece). Gerçekte 0.53.");
			result.track(ImGui::DragFloat("##sunSize", &environment.sunSize, 0.01f, 0.1f, 10.0f, "%.2f°", ImGuiSliderFlags_AlwaysClamp));
		}
		else if (environment.sky == SkyMode::Texture) {
			Gui::property("Görüntü", "360 derece panorama: genişliği yüksekliğinin iki katı, tercihen .hdr");
			UUID texture = environment.skyTexture.getID();
			result |= drawAssetField("##skyTexture", texture, AssetType::Texture, FieldContext{ &scene, context.assets });
			environment.skyTexture = Texture(texture);
			Gui::property("Dönüş", "Panoramanın dikey eksen etrafında dönüşü (derece)");
			result.track(ImGui::DragFloat("##skyRotation", &environment.skyRotation, 0.5f, -180.0f, 180.0f, "%.1f°", ImGuiSliderFlags_AlwaysClamp));
		}
		if (environment.sky != SkyMode::Color) {
			Gui::property("Parlaklık", "Gökyüzünün ve ondan gelen ışığın parlaklığı (güneşin kendi ışığı değişmez)");
			result.track(ImGui::DragFloat("##skyIntensity", &environment.skyIntensity, 0.01f, 0.0f, 16.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
		}
		Gui::endProperties();
	}

	if (scene.getEnvironment().sky == SkyMode::Color) {
		ImGui::SeparatorText("Ortam ışığı");
		if (Gui::beginProperties("##environment")) {
			Environment& environment = scene.getEnvironment();
			Gui::property("Renk", "Hiçbir ışığın doğrudan görmediği yüzeylerin aldığı ışık");
			result.track(ImGui::ColorEdit3("##ambientColor", &environment.ambientColor.r, ImGuiColorEditFlags_Float));
			Gui::property("Yoğunluk");
			result.track(ImGui::DragFloat("##ambientIntensity", &environment.ambientIntensity, 0.01f, 0.0f, 8.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
			Gui::endProperties();
		}
	}

	ImGui::SeparatorText("Pozlama ve ton eşleme");
	if (Gui::beginProperties("##exposure")) {
		Environment& environment = scene.getEnvironment();
		const bool automatic = environment.exposureMode == ExposureMode::Automatic;
		Gui::property("Pozlama", "Otomatik: göz gibi karanlıkta açılır, aydınlıkta kısılır.\n"
			"Sabit: görüntü her zaman aynı parlaklıkta.");
		int mode = static_cast<int>(environment.exposureMode);
		result.track(ImGui::Combo("##exposureMode", &mode, "Otomatik\0Sabit\0"));
		environment.exposureMode = static_cast<ExposureMode>(mode);
		Gui::property(automatic ? "Telafi (EV)" : "Pozlama (EV)",
			automatic ? "Otomatik pozlamanın üstüne: +1 iki kat aydınlık, -1 yarı yarıya" : "+1 iki kat aydınlık, -1 yarı yarıya, 0 olduğu gibi");
		result.track(ImGui::DragFloat("##exposure", &environment.exposure, 0.02f, -10.0f, 10.0f, "%+.2f", ImGuiSliderFlags_AlwaysClamp));
		if (automatic) {
			Gui::property("En fazla kısma (EV)", "Çok aydınlık sahnede görüntü en fazla bu kadar karartılır");
			result.track(ImGui::DragFloat("##autoExposureMin", &environment.autoExposureMin, 0.05f, -10.0f, 0.0f, "%+.1f", ImGuiSliderFlags_AlwaysClamp));
			Gui::property("En fazla açma (EV)", "Karanlık sahnede görüntü en fazla bu kadar aydınlatılır");
			result.track(ImGui::DragFloat("##autoExposureMax", &environment.autoExposureMax, 0.05f, 0.0f, 10.0f, "%+.1f", ImGuiSliderFlags_AlwaysClamp));
			Gui::property("Aydınlığa uyum", "Aydınlık bir yere çıkınca gözün alışma hızı (büyük = hızlı)");
			result.track(ImGui::DragFloat("##brightAdaptation", &environment.brightAdaptationSpeed, 0.05f, 0.0f, 20.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
			Gui::property("Karanlığa uyum", "Karanlık bir yere girince gözün alışma hızı (göz karanlığa daha yavaş alışır)");
			result.track(ImGui::DragFloat("##darkAdaptation", &environment.darkAdaptationSpeed, 0.05f, 0.0f, 20.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
		}
		Gui::property("Ton eşleme", "Parlak ışıkların ekrana nasıl sığdırıldığı.\n"
			"AgX: doğal, parlak renkler beyaza solar.\n"
			"ACES: sinematik, daha kontrastlı ve doygun.\n"
			"Yok: parlak yerler düz beyaz kesilir.");
		int toneMapping = static_cast<int>(environment.toneMapping);
		result.track(ImGui::Combo("##toneMapping", &toneMapping, "AgX\0ACES\0Yok\0"));
		environment.toneMapping = static_cast<ToneMapping>(toneMapping);
		Gui::endProperties();
	}
	if (context.renderer) {
		SceneRenderer::ViewExposure exposure;
		for (const char* view : { "Sahne", "Oyun" }) {
			if (scene.getEnvironment().exposureMode != ExposureMode::Automatic || !context.renderer->getViewExposure(view, exposure) || !exposure.automatic)
				continue;
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s görünümü: %+.2f EV (hedef %+.2f)", view, exposure.ev, exposure.targetEV);
			ImGui::PopStyleColor();
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Otomatik pozlamanın şu an uyguladığı değer. Sahnenin ortalama parlaklığı: %.3f", exposure.averageLuminance);
		}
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
			Gui::property("Tel kafes");
			ImGui::Checkbox("##wireframe", &settings.wireframe);
			Gui::property("Frustum culling", "Kameranın görmediği nesneler çizilmez");
			ImGui::Checkbox("##culling", &settings.frustumCulling);
			Gui::property("Debug çizimleri", "Sahne görünümündeki ızgara, ışık ve seçim çizgileri");
			ImGui::Checkbox("##debugDraw", &settings.debugDraw);
			Gui::property("Gölge kaskatları", "Yüzeyler güneş gölgesinin hangi kaskatından okunduğuna göre renklenir (kırmızı, yeşil, mavi, sarı: yakından uzağa)");
			ImGui::Checkbox("##shadowCascades", &settings.showShadowCascades);
			Gui::endProperties();
		}
		const SceneRenderStats& stats = context.renderer->getLastStats();
		ImGui::TextDisabled("Son görünüm: %u çizim, %u renderer, %u kırpıldı, %u ışık, %u gölge çizimi", stats.drawCalls, stats.renderers, stats.culled,
			stats.lights, stats.shadowDrawCalls);
	}
	ImGui::End();
}
