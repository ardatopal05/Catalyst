#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"
#include "Core/Log/LogBuffer.h"

#include <imgui/imgui.h>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }
	class AssetManager;
	class Scene;
	struct Environment;
	struct SceneRenderSettings;
	struct SceneRenderStats;
	class SceneRenderer;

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
			// Kopyalanamaz: DLL'den dışa açılan sınıfta derleyici kopyalamayı da üretir ve ImGuiTextFilter'ın kopyası ImGui'nin
			// tamamlanmamış bir tipini gerektirir.
			LogConsolePanel() = default;
			LogConsolePanel(const LogConsolePanel&) = delete;
			LogConsolePanel& operator=(const LogConsolePanel&) = delete;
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

		// Sahne renderer'ının ayarları, son çizimin sayıları ve sahnenin ortam ışığı.
		CATALYST_API void drawRenderSettingsPanel(SceneRenderSettings& settings, Environment& environment, const SceneRenderStats* stats = nullptr,
			bool* open = nullptr);

		// Görünümlerin render graph'ları (pencere içeriği; çağıran Begin/End yapar): pass'ler (GPU süreleri, atılanlar,
		// bariyerler), ara texture'lar (boyut, format, ömür, paylaşılan fiziksel texture), graph'ın CPU maliyeti ve debug
		// görünümü seçimi. debugTextures: görünüm adı -> çıktısında gösterilen texture (RenderView::debugTexture).
		class CATALYST_API RenderGraphPanel {
		public:
			void draw(const SceneRenderer& renderer, const RHI::Device& device, std::unordered_map<std::string, std::string>& debugTextures);
		private:
			std::string m_view;
		};

		// Materyalin parametreleri (shader'ından, reflection ile), texture'ları ve çizim ayarları; düzenlenebilir.
		CATALYST_API void drawMaterialEditor(AssetManager& assets, UUID material);

		// Sahne hiyerarşisi (ağaç) ve seçili entity'nin bileşenleri (basit bir Inspector). Değişiklikler doğrudan
		// bileşenlere yazılır; Faz 7'nin editöründe undo'lu komutlarla yapılacak.
		class CATALYST_API SceneHierarchyPanel {
		public:
			void draw(Scene& scene, bool* open = nullptr);
			Entity getSelection() const { return m_selection; }
			void setSelection(Entity entity) { m_selection = entity; }
		private:
			void drawEntityNode(Entity entity);
			void drawInspector(Entity entity);
			Entity m_selection;
		};
	}
}
