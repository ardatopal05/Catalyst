#include "Panels/SettingsWindows.h"
#include "EditorContext.h"
#include "Scripting/ExternalEditor.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#include <algorithm>

using namespace Catalyst;
using namespace Catalyst::Editor;

void ProjectSettingsWindow::onImGuiRender(EditorContext& context) {
	if (!open)
		return;
	ImGui::SetNextWindowSize(ImVec2(520.0f, 320.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	Project& project = context.project;
	ProjectSettings& settings = project.getSettings();
	if (!ImGui::IsAnyItemActive())
		m_nameBuffer = settings.name;
	bool changed = false;
	if (Gui::beginProperties("##project")) {
		Gui::property("Ad");
		Gui::inputText("##name", m_nameBuffer);
		if (ImGui::IsItemDeactivatedAfterEdit() && !m_nameBuffer.empty()) {
			settings.name = m_nameBuffer;
			changed = true;
		}

		Gui::property("Başlangıç sahnesi", "Oyun açılınca yüklenen sahne (editör de son açık sahne yoksa bununla açılır).");
		const AssetMetadata* start = context.assets->getMetadata(settings.startScene);
		if (ImGui::BeginCombo("##startScene", start ? start->path.c_str() : "(yok)")) {
			for (const AssetMetadata* metadata : context.assets->getAssets()) {
				if (metadata->type != AssetType::Scene || !metadata->hasFile() || metadata->missing)
					continue;
				if (ImGui::Selectable(metadata->path.c_str(), metadata->id == settings.startScene)) {
					settings.startScene = metadata->id;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}

		Gui::property("Grafik API'si", "Editörün ve oyunun açıldığı API. Çalışırken değiştirmek için Grafik menüsü.");
		const char* apis[] = { "OpenGL", "Vulkan" };
		int api = settings.graphicsAPI == GraphicsAPI::Vulkan ? 1 : 0;
		if (ImGui::Combo("##api", &api, apis, IM_ARRAYSIZE(apis))) {
			settings.graphicsAPI = api == 1 ? GraphicsAPI::Vulkan : GraphicsAPI::OpenGL;
			changed = true;
		}

		Gui::property("Asset klasörü");
		ImGui::TextDisabled("%s", settings.assetsDirectory.generic_string().c_str());
		Gui::property("Proje dosyası");
		ImGui::TextDisabled("%s", project.getFilePath().filename().string().c_str());
		Gui::endProperties();
	}
	ImGui::SeparatorText("Sonraki fazlarda");
	ImGui::TextDisabled("Input eşlemeleri ve fizik katmanları (Faz 9), build ayarları (Faz 12).");
	if (changed) {
		std::string error;
		if (!project.save(&error))
			CATALYST_ERROR("Proje kaydedilemedi: {0}", error);
	}
	ImGui::End();
}

void PreferencesWindow::onImGuiRender(EditorContext& /*context*/) {
	if (!open)
		return;
	ImGui::SetNextWindowSize(ImVec2(560.0f, 480.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	bool changed = false;
	if (Gui::beginProperties("##preferences")) {
		Gui::property("Arayüz ölçeği", "Yazı tipi ve boşluklar (yüksek çözünürlüklü ekranlar). Editör yeniden açılınca uygulanır.");
		if (ImGui::SliderFloat("##scale", &m_preferences.uiScale, 0.75f, 2.0f, "%.2fx")) {
			m_preferences.uiScale = std::clamp(m_preferences.uiScale, 0.75f, 2.0f);
			changed = true;
		}
		Gui::property("Play'de konsolu temizle");
		if (ImGui::Checkbox("##clearOnPlay", &m_clearConsoleOnPlay)) {
			m_preferences.clearConsoleOnPlay = m_clearConsoleOnPlay;
			changed = true;
		}
		Gui::property("Script düzenleyici", "Script'e çift tıklayınca ve Konsol'daki derleme hatasına çift tıklayınca açılan program.");
		const ExternalEditorKind current = ExternalEditor::fromString(m_preferences.externalEditor).value_or(ExternalEditor::getDefault());
		if (ImGui::BeginCombo("##externalEditor", ExternalEditor::getName(current))) {
			for (const ExternalEditorKind kind : { ExternalEditorKind::VisualStudio, ExternalEditorKind::VisualStudioCode, ExternalEditorKind::System }) {
				const bool available = ExternalEditor::find(kind).has_value();
				const std::string label = std::string(ExternalEditor::getName(kind)) + (available ? "" : "  (bulunamadı)");
				if (ImGui::Selectable(label.c_str(), kind == current, available ? 0 : ImGuiSelectableFlags_Disabled)) {
					m_preferences.externalEditor = std::string(ExternalEditor::toString(kind));
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		Gui::endProperties();
	}
	ImGui::SeparatorText("Kısayollar");
	static const char* shortcuts[][2] = {
		{ "Ctrl+N / Ctrl+O", "Yeni sahne / sahne aç" },
		{ "Ctrl+S / Ctrl+Shift+S", "Kaydet / farklı kaydet" },
		{ "Ctrl+Z / Ctrl+Y", "Geri al / yinele" },
		{ "Ctrl+C / Ctrl+V / Ctrl+D", "Kopyala / yapıştır / çoğalt" },
		{ "Delete, F2", "Sil, yeniden adlandır" },
		{ "F", "Seçili nesneye odaklan" },
		{ "W / E / R / Q", "Taşı / döndür / ölçekle / gizmo yok" },
		{ "Ctrl (sürüklerken)", "Yapış (snap)" },
		{ "Ctrl+P / Ctrl+Shift+P", "Oynat-durdur / duraklat" },
		{ "Sağ tık + WASD/QE", "Sahnede uç (Shift hızlı, tekerlek hız)" },
		{ "Alt + sol tık, orta tık, tekerlek", "Yörünge, kaydır, yakınlaş" },
	};
	if (ImGui::BeginTable("##shortcuts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
		for (const auto& [keys, action] : shortcuts) {
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::TextUnformatted(keys);
			ImGui::TableSetColumnIndex(1);
			ImGui::TextDisabled("%s", action);
		}
		ImGui::EndTable();
	}
	if (changed)
		m_preferences.save();
	ImGui::End();
}
