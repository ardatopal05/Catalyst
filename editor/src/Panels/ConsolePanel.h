#pragma once
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <array>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Log mesajları (roadmap 7.3): seviye filtreleri (sayılarıyla), arama, aynı mesajları birleştirme (collapse),
	// temizle, Play'de otomatik temizleme. Motorun log tamponunu okur (Log::getBuffer).
	class ConsolePanel final : public Panel {
	public:
		ConsolePanel() : Panel("Console", "Konsol", ICON_FA_TERMINAL) {}
		void onImGuiRender(EditorContext& context) override;
		void clear();
		bool clearOnPlay = true;
	private:
		struct Row {
			LogEntry entry;
			uint32_t count = 1;
		};
		std::vector<Row> m_rows;
		uint64_t m_lastSequence = 0;
		std::array<bool, 6> m_showLevel{ false, false, true, true, true, true };	// trace/debug kapalı
		std::string m_filter;
		bool m_collapse = false;
		bool m_autoScroll = true;
		size_t m_selected = SIZE_MAX;
	};
}
