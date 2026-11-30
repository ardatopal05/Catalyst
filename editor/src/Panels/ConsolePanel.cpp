#include "Panels/ConsolePanel.h"
#include "EditorContext.h"
#include "Scripting/ExternalEditor.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cctype>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	const char* levelIcon(LogLevel level) {
		switch (level) {
		case LogLevel::Trace:
		case LogLevel::Debug: return ICON_FA_BUG;
		case LogLevel::Info: return ICON_FA_CIRCLE_INFO;
		case LogLevel::Warn: return ICON_FA_TRIANGLE_EXCLAMATION;
		case LogLevel::Error:
		case LogLevel::Critical: return ICON_FA_CIRCLE_XMARK;
		}
		return ICON_FA_CIRCLE_INFO;
	}

	ImVec4 levelColor(LogLevel level) {
		switch (level) {
		case LogLevel::Trace:
		case LogLevel::Debug: return { 0.55f, 0.55f, 0.60f, 1.0f };
		case LogLevel::Info: return { 0.85f, 0.85f, 0.88f, 1.0f };
		case LogLevel::Warn: return { 1.00f, 0.78f, 0.30f, 1.0f };
		case LogLevel::Error: return { 1.00f, 0.42f, 0.40f, 1.0f };
		case LogLevel::Critical: return { 1.00f, 0.25f, 0.55f, 1.0f };
		}
		return { 1, 1, 1, 1 };
	}

	std::string toLower(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}
}

void ConsolePanel::clear() {
	m_rows.clear();
	m_selected = SIZE_MAX;
	Log::getBuffer().clear();
	m_lastSequence = Log::getBuffer().getLastSequence();
}

void ConsolePanel::onImGuiRender(EditorContext& context) {
	// Yeni mesajlar (panel kapalıyken de toplanır: açılınca kaybolmuş olmasın).
	std::vector<LogEntry> incoming;
	Log::getBuffer().copySince(m_lastSequence, incoming);
	for (LogEntry& entry : incoming) {
		m_lastSequence = entry.sequence;
		m_rows.push_back({ std::move(entry), 1 });
	}
	if (m_rows.size() > LogBuffer::Capacity)
		m_rows.erase(m_rows.begin(), m_rows.begin() + static_cast<ptrdiff_t>(m_rows.size() - LogBuffer::Capacity));
	if (!open)
		return;
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}

	// Araç çubuğu
	if (ImGui::Button(ICON_FA_TRASH "  Temizle"))
		clear();
	ImGui::SameLine();
	if (Gui::toggleButton("Birleştir", m_collapse, "Aynı mesajları tek satırda, sayısıyla göster"))
		m_collapse = !m_collapse;
	ImGui::SameLine();
	if (Gui::toggleButton("Play'de temizle", clearOnPlay, "Play'e basınca konsol temizlenir"))
		clearOnPlay = !clearOnPlay;
	ImGui::SameLine();
	if (Gui::toggleButton(ICON_FA_ARROW_DOWN, m_autoScroll, "Otomatik kaydır"))
		m_autoScroll = !m_autoScroll;
	ImGui::SameLine();
	// Seviye filtreleri (sayılarıyla)
	const struct { LogLevel level; const char* label; } filters[] = {
		{ LogLevel::Info, ICON_FA_CIRCLE_INFO }, { LogLevel::Warn, ICON_FA_TRIANGLE_EXCLAMATION }, { LogLevel::Error, ICON_FA_CIRCLE_XMARK },
	};
	for (const auto& filter : filters) {
		const size_t index = static_cast<size_t>(filter.level);
		uint64_t count = Log::getBuffer().getCount(filter.level);
		if (filter.level == LogLevel::Error)
			count += Log::getBuffer().getCount(LogLevel::Critical);
		const std::string label = std::format("{} {}", filter.label, count);
		ImGui::PushStyleColor(ImGuiCol_Text, levelColor(filter.level));
		const bool clicked = Gui::toggleButton(label.c_str(), m_showLevel[index]);
		ImGui::PopStyleColor();
		if (clicked) {
			m_showLevel[index] = !m_showLevel[index];
			if (filter.level == LogLevel::Error)
				m_showLevel[static_cast<size_t>(LogLevel::Critical)] = m_showLevel[index];
		}
		ImGui::SameLine();
	}
	bool debug = m_showLevel[static_cast<size_t>(LogLevel::Debug)];
	if (Gui::toggleButton(ICON_FA_BUG, debug, "Ayrıntılı (debug/trace) mesajlar")) {
		m_showLevel[static_cast<size_t>(LogLevel::Debug)] = !debug;
		m_showLevel[static_cast<size_t>(LogLevel::Trace)] = !debug;
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	Gui::inputText("##filter", m_filter);
	if (m_filter.empty() && !ImGui::IsItemActive()) {
		const ImVec2 min = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + ImGui::GetStyle().FramePadding.x, min.y + ImGui::GetStyle().FramePadding.y),
			ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_FA_MAGNIFYING_GLASS "  Ara");
	}
	ImGui::Separator();

	// Görünen satırlar (birleştirmede aynı seviye + metin tek satır)
	const std::string filter = toLower(m_filter);
	std::vector<Row> visible;
	for (const Row& row : m_rows) {
		if (!m_showLevel[static_cast<size_t>(row.entry.level)])
			continue;
		if (!filter.empty() && toLower(row.entry.message).find(filter) == std::string::npos)
			continue;
		if (m_collapse) {
			const auto it = std::find_if(visible.begin(), visible.end(), [&](const Row& other) {
				return other.entry.level == row.entry.level && other.entry.message == row.entry.message;
			});
			if (it != visible.end()) {
				++it->count;
				it->entry.time = row.entry.time;
				continue;
			}
		}
		visible.push_back(row);
	}

	const float detailHeight = m_selected < visible.size() ? ImGui::GetTextLineHeightWithSpacing() * 4.0f : 0.0f;
	ImGui::BeginChild("##log", ImVec2(0.0f, -detailHeight), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(visible.size()));
	while (clipper.Step()) {
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
			const Row& row = visible[static_cast<size_t>(i)];
			ImGui::PushID(i);
			ImGui::PushStyleColor(ImGuiCol_Text, levelColor(row.entry.level));
			const std::string first = row.entry.message.substr(0, row.entry.message.find('\n'));
			const std::string line = std::format("{}  [{}] {}{}", levelIcon(row.entry.level), row.entry.time.substr(0, 8), first,
				row.count > 1 ? std::format("   ({})", row.count) : std::string());
			if (ImGui::Selectable(line.c_str(), m_selected == static_cast<size_t>(i), ImGuiSelectableFlags_AllowDoubleClick))
				m_selected = static_cast<size_t>(i);
			ImGui::PopStyleColor();
			// Derleme hatası gibi kaynak konumu olan mesaj (dosya(satır,sütun): ...): çift tık kodda açar.
			const std::optional<SourceLocation> location = ExternalEditor::parseLocation(row.entry.message, context.project.getRoot());
			if (location && context.openScript) {
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					context.openScript(location->file, location->line, location->column);
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
					ImGui::SetTooltip("Çift tık: kodda aç (%d. satır)", location->line);
			}
			if (ImGui::BeginPopupContextItem("##row")) {
				if (location && context.openScript && ImGui::MenuItem(ICON_FA_CODE "  Kodda aç"))
					context.openScript(location->file, location->line, location->column);
				if (ImGui::MenuItem(ICON_FA_COPY "  Kopyala"))
					ImGui::SetClipboardText(row.entry.message.c_str());
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
	}
	if (m_autoScroll && !incoming.empty())
		ImGui::SetScrollHereY(1.0f);
	ImGui::EndChild();
	// Seçili mesajın tamamı (çok satırlı mesajlar, uzun yollar)
	if (m_selected < visible.size()) {
		ImGui::Separator();
		ImGui::BeginChild("##detail");
		ImGui::TextWrapped("%s", visible[m_selected].entry.message.c_str());
		ImGui::EndChild();
	}
	ImGui::End();
}
