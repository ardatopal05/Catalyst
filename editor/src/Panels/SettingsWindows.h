#pragma once
#include "EditorPreferences.h"
#include "Panels/Panel.h"

#include <Catalyst/KeyCodes.h>

#include <array>
#include <cstddef>

#include <string>

namespace Catalyst::Editor {
	// Proje Ayarları: Genel (ad, başlangıç sahnesi, grafik API'si; .cproject), Girdi (input action'ları, roadmap 9.2;
	// ProjectSettings/Input.yaml), Fizik (yerçekimi, adım, katman çarpışma matrisi; Physics.yaml) ve Katmanlar (adlar;
	// Layers.yaml). Her değişiklik hemen kaydedilir.
	class ProjectSettingsWindow final : public Panel {
	public:
		ProjectSettingsWindow() : Panel("ProjectSettings", "Proje Ayarları", ICON_FA_GEAR) { open = false; }
		void onImGuiRender(EditorContext& context) override;
	private:
		void drawGeneral(EditorContext& context);
		void drawInput(EditorContext& context);
		void drawPhysics(EditorContext& context);
		void drawLayers(EditorContext& context);
		void drawAudio(EditorContext& context);
		// Bir tuş seçici: tıklanınca sıradaki tuşa basışı yakalar (Escape iptal). binding/slot: seçili action'daki yeri.
		bool keyPicker(const char* id, KeyCode& key, size_t binding, size_t slot, float width = 96.0f);

		std::string m_nameBuffer;
		size_t m_selectedAction = 0;
		std::string m_actionNameBuffer;
		// Tuş yakalanan yer: seçili action'ın bağlaması ve tuş yuvası (liste her frame kopyalandığı için işaretçi değil).
		size_t m_listenBinding = SIZE_MAX, m_listenSlot = 0;
		// Katman adı kutuları (düzenlenirken listeden ayrı)
		std::array<std::string, 32> m_layerBuffers;
		// Açılması istenen sekme (bir frame boyunca seçili yapılır)
		std::string m_selectTab;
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
