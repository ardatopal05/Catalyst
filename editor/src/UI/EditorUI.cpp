#include "UI/EditorUI.h"

#include <Catalyst.h>

#include <imgui/imgui_internal.h>

using namespace Catalyst;

void Editor::Gui::loadFonts(const std::filesystem::path& resources, float scale) {
	ImGuiIO& io = ImGui::GetIO();
	const std::filesystem::path text = resources / "fonts" / "Inter.ttf";
	const std::filesystem::path icons = resources / "fonts" / "FontAwesome6-Solid.ttf";
	std::error_code ec;
	if (!std::filesystem::exists(text, ec) || !std::filesystem::exists(icons, ec)) {
		CATALYST_WARN("Editör yazı tipleri bulunamadı ({0}); varsayılan yazı tipi kullanılıyor.", resources.string());
		return;
	}
	io.Fonts->Clear();
	// İkonlar metin yazı tipine katılır: "ICON_FA_CUBE \" Küp\"" tek bir dizgi olarak yazılır.
	static const ImWchar iconRanges[] = { ICON_MIN_FA, ICON_MAX_FA, 0 };
	ImFontConfig config;
	config.OversampleH = 2;
	// Inter'in de özel kullanım alanında (PUA) harfleri var: ikonların aralığı ondan alınmaz, yoksa bazı ikonların
	// (ör. ICON_FA_DISPLAY) yerine Inter'in küçük harfleri çizilir.
	config.GlyphExcludeRanges = iconRanges;
	ImFont* font = io.Fonts->AddFontFromFileTTF(text.string().c_str(), 15.0f * scale, &config);

	ImFontConfig iconConfig;
	iconConfig.MergeMode = true;
	iconConfig.PixelSnapH = true;
	iconConfig.GlyphMinAdvanceX = 15.0f * scale;	// ikonlar aynı genişlikte: listelerde hizalı
	iconConfig.GlyphOffset.y = 0.5f * scale;
	io.Fonts->AddFontFromFileTTF(icons.string().c_str(), 13.0f * scale, &iconConfig, iconRanges);
	io.FontDefault = font;
}

void Editor::Gui::applyTheme(float scale) {
	ImGuiStyle& style = ImGui::GetStyle();
	style = ImGuiStyle();
	ImGui::StyleColorsDark(&style);
	style.WindowRounding = 3.0f;
	style.ChildRounding = 3.0f;
	style.FrameRounding = 3.0f;
	style.PopupRounding = 3.0f;
	style.GrabRounding = 3.0f;
	style.TabRounding = 3.0f;
	style.ScrollbarRounding = 6.0f;
	style.WindowBorderSize = 1.0f;
	style.FrameBorderSize = 0.0f;
	style.TabBorderSize = 0.0f;
	style.WindowPadding = { 8.0f, 8.0f };
	style.FramePadding = { 6.0f, 4.0f };
	style.ItemSpacing = { 8.0f, 5.0f };
	style.ItemInnerSpacing = { 5.0f, 4.0f };
	style.IndentSpacing = 16.0f;
	style.ScrollbarSize = 13.0f;
	style.GrabMinSize = 9.0f;
	style.WindowMenuButtonPosition = ImGuiDir_None;
	style.SeparatorTextBorderSize = 1.0f;

	// Unity'ye yakın, nötr gri bir tema; vurgu rengi mavi.
	ImVec4* c = style.Colors;
	const ImVec4 background{ 0.157f, 0.157f, 0.165f, 1.0f };
	const ImVec4 panel{ 0.192f, 0.192f, 0.200f, 1.0f };
	const ImVec4 frame{ 0.110f, 0.110f, 0.118f, 1.0f };
	const ImVec4 frameHovered{ 0.150f, 0.150f, 0.160f, 1.0f };
	const ImVec4 accent{ 0.227f, 0.475f, 0.847f, 1.0f };
	const ImVec4 accentHover{ 0.290f, 0.545f, 0.910f, 1.0f };
	const ImVec4 header{ 0.250f, 0.255f, 0.270f, 1.0f };
	c[ImGuiCol_Text] = { 0.88f, 0.88f, 0.89f, 1.0f };
	c[ImGuiCol_TextDisabled] = { 0.50f, 0.50f, 0.53f, 1.0f };
	c[ImGuiCol_WindowBg] = panel;
	c[ImGuiCol_ChildBg] = { 0, 0, 0, 0 };
	c[ImGuiCol_PopupBg] = { 0.135f, 0.135f, 0.142f, 0.98f };
	c[ImGuiCol_Border] = { 0.08f, 0.08f, 0.09f, 1.0f };
	c[ImGuiCol_BorderShadow] = { 0, 0, 0, 0 };
	c[ImGuiCol_FrameBg] = frame;
	c[ImGuiCol_FrameBgHovered] = frameHovered;
	c[ImGuiCol_FrameBgActive] = { 0.18f, 0.18f, 0.19f, 1.0f };
	c[ImGuiCol_TitleBg] = background;
	c[ImGuiCol_TitleBgActive] = background;
	c[ImGuiCol_TitleBgCollapsed] = background;
	c[ImGuiCol_MenuBarBg] = background;
	c[ImGuiCol_ScrollbarBg] = { 0, 0, 0, 0 };
	c[ImGuiCol_ScrollbarGrab] = { 0.32f, 0.32f, 0.34f, 1.0f };
	c[ImGuiCol_ScrollbarGrabHovered] = { 0.40f, 0.40f, 0.42f, 1.0f };
	c[ImGuiCol_ScrollbarGrabActive] = { 0.48f, 0.48f, 0.50f, 1.0f };
	c[ImGuiCol_CheckMark] = accentHover;
	c[ImGuiCol_SliderGrab] = accent;
	c[ImGuiCol_SliderGrabActive] = accentHover;
	c[ImGuiCol_Button] = { 0.265f, 0.265f, 0.280f, 1.0f };
	c[ImGuiCol_ButtonHovered] = { 0.330f, 0.330f, 0.350f, 1.0f };
	c[ImGuiCol_ButtonActive] = accent;
	c[ImGuiCol_Header] = header;
	c[ImGuiCol_HeaderHovered] = { 0.300f, 0.305f, 0.325f, 1.0f };
	c[ImGuiCol_HeaderActive] = { 0.175f, 0.330f, 0.560f, 1.0f };
	c[ImGuiCol_Separator] = { 0.10f, 0.10f, 0.11f, 1.0f };
	c[ImGuiCol_SeparatorHovered] = accent;
	c[ImGuiCol_SeparatorActive] = accentHover;
	c[ImGuiCol_ResizeGrip] = { 0, 0, 0, 0 };
	c[ImGuiCol_ResizeGripHovered] = accent;
	c[ImGuiCol_ResizeGripActive] = accentHover;
	c[ImGuiCol_Tab] = background;
	c[ImGuiCol_TabHovered] = { 0.26f, 0.26f, 0.28f, 1.0f };
	c[ImGuiCol_TabSelected] = panel;
	c[ImGuiCol_TabSelectedOverline] = accent;
	c[ImGuiCol_TabDimmed] = background;
	c[ImGuiCol_TabDimmedSelected] = panel;
	c[ImGuiCol_TabDimmedSelectedOverline] = { 0, 0, 0, 0 };
	c[ImGuiCol_DockingPreview] = { accent.x, accent.y, accent.z, 0.6f };
	c[ImGuiCol_DockingEmptyBg] = background;
	c[ImGuiCol_TableHeaderBg] = header;
	c[ImGuiCol_TableBorderStrong] = { 0.10f, 0.10f, 0.11f, 1.0f };
	c[ImGuiCol_TableBorderLight] = { 0.14f, 0.14f, 0.15f, 1.0f };
	c[ImGuiCol_TableRowBgAlt] = { 1.0f, 1.0f, 1.0f, 0.02f };
	c[ImGuiCol_TextSelectedBg] = { accent.x, accent.y, accent.z, 0.45f };
	c[ImGuiCol_DragDropTarget] = accentHover;
	c[ImGuiCol_NavCursor] = accent;
	c[ImGuiCol_ModalWindowDimBg] = { 0.0f, 0.0f, 0.0f, 0.45f };
	style.ScaleAllSizes(scale);
}

bool Editor::Gui::beginProperties(const char* id) {
	if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
		return false;
	ImGui::TableSetupColumn("ad", ImGuiTableColumnFlags_WidthStretch, 0.38f);
	ImGui::TableSetupColumn("değer", ImGuiTableColumnFlags_WidthStretch, 0.62f);
	return true;
}

void Editor::Gui::endProperties() {
	ImGui::EndTable();
}

void Editor::Gui::property(const char* label, const char* tooltip, bool overridden) {
	ImGui::TableNextRow();
	ImGui::TableSetColumnIndex(0);
	if (overridden) {
		const ImVec2 cursor = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(cursor.x - 5.0f, cursor.y), ImVec2(cursor.x - 2.0f, cursor.y + ImGui::GetFrameHeight()),
			ImGui::GetColorU32(PrefabColor));
		ImGui::PushStyleColor(ImGuiCol_Text, PrefabColor);
	}
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(label);
	if (overridden)
		ImGui::PopStyleColor();
	if (tooltip && *tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("%s", tooltip);
	ImGui::TableSetColumnIndex(1);
	ImGui::SetNextItemWidth(-FLT_MIN);
}

namespace {
	int resizeCallback(ImGuiInputTextCallbackData* data) {
		if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
			auto* value = static_cast<std::string*>(data->UserData);
			value->resize(static_cast<size_t>(data->BufTextLen));
			data->Buf = value->data();
		}
		return 0;
	}
}

bool Editor::Gui::inputText(const char* id, std::string& value, ImGuiInputTextFlags flags) {
	flags |= ImGuiInputTextFlags_CallbackResize;
	return ImGui::InputText(id, value.data(), value.capacity() + 1, flags, resizeCallback, &value);
}

bool Editor::Gui::inputTextMultiline(const char* id, std::string& value, float height, ImGuiInputTextFlags flags) {
	flags |= ImGuiInputTextFlags_CallbackResize;
	return ImGui::InputTextMultiline(id, value.data(), value.capacity() + 1, ImVec2(-FLT_MIN, height), flags, resizeCallback, &value);
}

bool Editor::Gui::toggleButton(const char* label, bool active, const char* tooltip) {
	if (active)
		ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
	const bool clicked = ImGui::Button(label);
	if (active)
		ImGui::PopStyleColor();
	if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("%s", tooltip);
	return clicked;
}

void Editor::Gui::hint(const char* text) {
	ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	ImGui::TextWrapped("%s", text);
	ImGui::PopStyleColor();
}

void Editor::Gui::centeredText(const char* text) {
	const float width = ImGui::CalcTextSize(text).x;
	ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (ImGui::GetContentRegionAvail().x - width) * 0.5f));
	ImGui::TextDisabled("%s", text);
}
