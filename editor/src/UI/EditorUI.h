#pragma once
#include "UI/IconsFontAwesome6.h"

#include <imgui/imgui.h>

#include <filesystem>
#include <string>

// Editörün görünümü (roadmap 7.7): yazı tipleri (Inter + Font Awesome ikonları), koyu tema ve Inspector'daki hizalı
// "özellik satırları". Her panel aynı yardımcıları kullanır; widget'lar elle hizalanmaz.
namespace Catalyst::Editor::Gui {
	// resources: editor/resources. scale: arayüz ölçeği (Tercihler, DPI).
	void loadFonts(const std::filesystem::path& resources, float scale);
	void applyTheme(float scale);

	// Sürükle-bırak yükleri
	inline constexpr const char* EntityPayload = "CATALYST_ENTITIES";	// UUID'ler (uint64_t dizisi)
	inline constexpr const char* AssetPayload = "CATALYST_ASSET";		// tek UUID (uint64_t)

	// İki sütunlu özellik tablosu: solda ad, sağda tam genişlikte widget.
	bool beginProperties(const char* id);
	void endProperties();
	// Yeni bir satır başlatır ve değer sütununa geçer (sıradaki widget tam genişlikte). tooltip: ada gelince.
	// overridden: prefab örneğinde prefab'dan farklı (etiket mavi, solunda çizgi; Unity'deki gibi).
	void property(const char* label, const char* tooltip = nullptr, bool overridden = false);
	// Prefab örneklerinin rengi (Hiyerarşi, Inspector).
	inline constexpr ImVec4 PrefabColor{ 0.45f, 0.72f, 1.0f, 1.0f };

	// std::string için metin kutusu (ImGui'nin kendi std::string desteği derlenmiyor).
	bool inputText(const char* id, std::string& value, ImGuiInputTextFlags flags = 0);
	// Çok satırlı metin kutusu (genişlik: kalan alan).
	bool inputTextMultiline(const char* id, std::string& value, float height, ImGuiInputTextFlags flags = 0);
	// Seçili (açık) görünen ikon düğmesi; tıklanınca true.
	bool toggleButton(const char* label, bool active, const char* tooltip = nullptr);
	// Soluk renkli açıklama metni (sarmalı).
	void hint(const char* text);
	// Bir kenar boşluğu bırakarak ortalanmış metin.
	void centeredText(const char* text);
}
