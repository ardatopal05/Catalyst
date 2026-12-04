#pragma once
#include "Panels/Panel.h"
#include "Platform/FileWatcher.h"
#include "ThumbnailRenderer.h"

#include <Catalyst.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Proje paneli / Content Browser (roadmap 7.3): projenin asset klasörü. Solda klasör ağacı, sağda ızgara
	// (texture'lar kendi görüntüsüyle, materyal/mesh/modeller önizlemeyle). Oluştur menüsü (klasör, materyal, sahne,
	// script); yeniden adlandır, sil (Geri Dönüşüm Kutusu'na), klasöre sürükleyerek taşı: hepsi .meta'sıyla birlikte,
	// asset kimlikleri değişmez. Asset'ler sahneye, Hiyerarşi'ye ve Inspector alanlarına sürüklenebilir.
	class ContentBrowserPanel final : public Panel {
	public:
		ContentBrowserPanel() : Panel("Project", "Proje", ICON_FA_FOLDER_OPEN) {}
		void onImGuiRender(EditorContext& context) override;
		ThumbnailRenderer& getThumbnails() { return m_thumbnails; }
		// Klasöre git (asset klasörünün içinde olmalı).
		void navigate(const std::filesystem::path& folder) {
			m_current = folder;
			m_filter.clear();
			m_dirty = true;
		}
	private:
		struct Item {
			std::filesystem::path path;
			std::string name;
			bool directory = false;
			UUID id = UUID::invalid();
			AssetType type = AssetType::None;
		};
		// Klasör ağacı (soldaki): diskten yalnızca bir şey değişince okunur, her frame değil.
		struct Folder {
			std::filesystem::path path;
			std::string name;	// UTF-8
			std::string id;		// ImGui kimliği (tam yol, UTF-8)
			std::vector<Folder> children;
		};
		void refresh(EditorContext& context);
		static void scanFolders(Folder& folder);
		void drawTree(EditorContext& context, const Folder& folder);
		void drawBreadcrumb(EditorContext& context);
		void drawGrid(EditorContext& context);
		void drawItem(EditorContext& context, const Item& item, float tileSize);
		void drawCreateMenu(EditorContext& context);
		void drawModals(EditorContext& context);
		void folderDropTarget(EditorContext& context, const std::filesystem::path& folder);
		// Bir klasöre bırakılanlar: asset taşınır, Hiyerarşi'den entity prefab olur.
		void acceptDrops(EditorContext& context, const std::filesystem::path& folder);

		// Dosya işlemleri (.meta'sıyla birlikte)
		std::filesystem::path uniquePath(const std::filesystem::path& folder, const std::string& stem, const std::string& extension) const;
		bool movePath(EditorContext& context, const std::filesystem::path& from, const std::filesystem::path& to);
		void registerFile(EditorContext& context, const std::filesystem::path& path, bool select);
		void createFolder(EditorContext& context);
		void createMaterial(EditorContext& context);
		void createScene(EditorContext& context);
		void createScript(EditorContext& context);
		void beginRename(const Item& item);

		std::filesystem::path m_root, m_current;
		std::vector<Item> m_items;
		Folder m_tree;
		// Asset klasörünü izler: liste ve ağaç yalnızca değişiklik olunca (Explorer'dan yapılanlar dahil) tazelenir.
		std::unique_ptr<FileWatcher> m_watcher;
		float m_refreshTimer = 0.0f;
		bool m_dirty = true;
		std::string m_filter;
		float m_tileSize = 84.0f;
		std::filesystem::path m_selectedPath;
		std::filesystem::path m_renaming;
		std::string m_renameBuffer;
		bool m_focusRename = false;
		std::filesystem::path m_pendingDelete;
		bool m_openDeleteModal = false;
		ThumbnailRenderer m_thumbnails;
	};
}
