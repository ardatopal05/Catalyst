#pragma once
#include "Core/Base.h"
#include "Core/Log/LogBuffer.h"

#include <imgui/imgui.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }
	struct SceneEnvironment;
	struct SceneRenderSettings;

	// Motorun hazır debug panelleri (roadmap 3.1). Her biri bir ImGui penceresi çizer; open nullptr değilse pencerenin
	// kapatma düğmesi onu false yapar. Faz 7'de editörün panelleri bunlardan türeyecek.
	namespace UI {
		// FPS, frame süresi grafiği, draw call / üçgen sayıları, grafik cihazı bilgisi, vsync.
		class CATALYST_API StatsPanel {
		public:
			void draw(RHI::Device& device, bool* open = nullptr);
		private:
			static constexpr size_t HistorySize = 240;
			std::array<float, HistorySize> m_frameTimes{};
			size_t m_historyOffset = 0;
		};

		// Son log mesajları: seviye ve metin filtresi, otomatik kaydırma, temizle/kopyala.
		class CATALYST_API LogConsolePanel {
		public:
			void draw(bool* open = nullptr);
		private:
			std::vector<LogEntry> m_entries;
			uint64_t m_lastSequence = 0;
			std::array<bool, 6> m_showLevel{ false, true, true, true, true, true };	// trace kapalı
			ImGuiTextFilter m_filter;
			bool m_autoScroll = true;
		};

		// Yüklü shader'lar, derleme durumları ve "yeniden yükle" düğmeleri.
		CATALYST_API void drawShaderPanel(RHI::Device& device, bool* open = nullptr);

		// Sahne renderer'ının ayarları ve aydınlatma ortamı (clear color, wireframe, ışık).
		CATALYST_API void drawRenderSettingsPanel(SceneRenderSettings& settings, SceneEnvironment& environment, bool* open = nullptr);
	}
}
