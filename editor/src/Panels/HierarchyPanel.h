#pragma once
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <optional>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Sahnedeki entity'lerin ağacı (roadmap 7.3): seçme (Ctrl: ekle/çıkar, Shift: aralık), sürükle-bırak ile taşıma ve
	// sıralama, sağ tık menüsü (oluştur, yeniden adlandır, çoğalt, sil), arama. Değişiklikler komutla (undo'lu).
	class HierarchyPanel final : public Panel {
	public:
		HierarchyPanel() : Panel("Hierarchy", "Hiyerarşi", ICON_FA_SITEMAP) {}
		void onImGuiRender(EditorContext& context) override;
		// F2: seçili entity'yi yeniden adlandırmaya başlar.
		void beginRename(EditorContext& context);
	private:
		struct Drop {
			std::vector<UUID> entities;
			UUID parent = UUID::invalid();
			std::optional<size_t> index;
		};
		void drawEntity(EditorContext& context, Entity entity);
		void handleClick(EditorContext& context, Entity entity);
		void dragDrop(EditorContext& context, Entity entity);
		void drawContextMenu(EditorContext& context, Entity entity);

		std::string m_filter;
		UUID m_renaming = UUID::invalid();
		std::string m_renameBuffer;
		bool m_focusRename = false;
		UUID m_rangeAnchor = UUID::invalid();
		std::vector<UUID> m_visible;		// bu frame görünen satırlar (Shift ile aralık seçimi)
		std::vector<UUID> m_lastVisible;
		std::optional<Drop> m_drop;			// ağaç çizilirken değil, çizildikten sonra uygulanır
		uint64_t m_selectionVersion = 0;
		bool m_revealSelection = false;
	};
}
