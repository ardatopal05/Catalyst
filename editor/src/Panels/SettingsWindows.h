#pragma once
#include "EditorPreferences.h"
#include "Panels/Panel.h"

#include <string>

namespace Catalyst::Editor {
	// Proje Ayarları (roadmap 7.3): .cproject'e yazılır (ad, başlangıç sahnesi, grafik API'si). Fizik katmanları ve
	// input eşlemeleri Faz 9'da buraya eklenecek.
	class ProjectSettingsWindow final : public Panel {
	public:
		ProjectSettingsWindow() : Panel("ProjectSettings", "Proje Ayarları", ICON_FA_GEAR) { open = false; }
		void onImGuiRender(EditorContext& context) override;
	private:
		std::string m_nameBuffer;
	};

	// Editör Tercihleri: kullanıcıya özel (bütün projelerde aynı). Arayüz ölçeği, konsol, kısayolların listesi.
	class PreferencesWindow final : public Panel {
	public:
		PreferencesWindow(EditorPreferences& preferences, bool& clearConsoleOnPlay)
			: Panel("Preferences", "Tercihler", ICON_FA_SLIDERS), m_preferences(preferences), m_clearConsoleOnPlay(clearConsoleOnPlay) { open = false; }
		void onImGuiRender(EditorContext& context) override;
	private:
		EditorPreferences& m_preferences;
		bool& m_clearConsoleOnPlay;
	};
}
