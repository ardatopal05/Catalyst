#pragma once
#include "EditorPreferences.h"
#include "Panels/Panel.h"

#include <Catalyst/KeyCodes.h>

#include <cstddef>

#include <string>

namespace Catalyst::Editor {
	// Proje Ayarları (roadmap 7.3): .cproject'e yazılır (ad, başlangıç sahnesi, grafik API'si). Fizik katmanları ve
	// input eşlemeleri Faz 9'da buraya eklenecek.
	// Proje Ayarları: Genel (ad, başlangıç sahnesi, grafik API'si) ve Girdi (input action'ları, roadmap 9.2).
	class ProjectSettingsWindow final : public Panel {
	public:
		ProjectSettingsWindow() : Panel("ProjectSettings", "Proje Ayarları", ICON_FA_GEAR) { open = false; }
		void onImGuiRender(EditorContext& context) override;
	private:
		void drawGeneral(EditorContext& context);
		void drawInput(EditorContext& context);
		// Bir tuş seçici: tıklanınca sıradaki tuşa basışı yakalar (Escape iptal). binding/slot: seçili action'daki yeri.
		bool keyPicker(const char* id, KeyCode& key, size_t binding, size_t slot, float width = 96.0f);

		std::string m_nameBuffer;
		size_t m_selectedAction = 0;
		std::string m_actionNameBuffer;
		// Tuş yakalanan yer: seçili action'ın bağlaması ve tuş yuvası (liste her frame kopyalandığı için işaretçi değil).
		size_t m_listenBinding = SIZE_MAX, m_listenSlot = 0;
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
