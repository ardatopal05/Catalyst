#include "Panels/ContentBrowserPanel.h"
#include "EditorActions.h"
#include "EditorContext.h"
#include "Scripting/ScriptProject.h"
#include "UI/EditorUI.h"
#include "UI/ImGuiTextures.h"

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>	// BeginDragDropTargetCustom (ızgaranın boş alanı)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(reinterpret_cast<const char*>(text.data()), text.size());
	}

	fs::path fromUtf8(const std::string& text) {
		return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
	}

	std::string toLower(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	fs::path metaOf(const fs::path& path) {
		fs::path meta = path;
		meta += ".meta";
		return meta;
	}

	const char* typeIcon(AssetType type, bool directory) {
		if (directory)
			return ICON_FA_FOLDER;
		switch (type) {
		case AssetType::Texture: return ICON_FA_IMAGE;
		case AssetType::Mesh: return ICON_FA_CUBE;
		case AssetType::Material: return ICON_FA_PALETTE;
		case AssetType::Model: return ICON_FA_CUBES;
		case AssetType::Scene: return ICON_FA_MOUNTAIN_SUN;
		case AssetType::Prefab: return ICON_FA_CUBE;
		case AssetType::AudioClip: return ICON_FA_FILE_AUDIO;
		case AssetType::AnimationClip: return ICON_FA_PERSON_RUNNING;
		case AssetType::Font: return ICON_FA_FONT;
		case AssetType::Shader: return ICON_FA_CODE;
		default: return ICON_FA_FILE;
		}
	}

	// Dosyayı (ve .meta'sını) Geri Dönüşüm Kutusu'na gönderir.
	bool moveToRecycleBin(const fs::path& path) {
		std::wstring list = path.wstring();
		list.push_back(L'\0');
		if (fs::exists(metaOf(path))) {
			list += metaOf(path).wstring();
			list.push_back(L'\0');
		}
		list.push_back(L'\0');
		SHFILEOPSTRUCTW operation{};
		operation.wFunc = FO_DELETE;
		operation.pFrom = list.c_str();
		operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
		return SHFileOperationW(&operation) == 0 && !operation.fAnyOperationsAborted;
	}

	void revealInExplorer(const fs::path& path) {
		const std::wstring arguments = L"/select,\"" + path.wstring() + L"\"";
		ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
	}

	EditorAssetManager* editorAssets(EditorContext& context) {
		return dynamic_cast<EditorAssetManager*>(context.assets);
	}
}

// --- Liste ---

void ContentBrowserPanel::refresh(EditorContext& context) {
	m_root = context.project.getAssetsDirectory();
	if (!m_watcher || m_watcher->getDirectory() != m_root)
		m_watcher = std::make_unique<FileWatcher>(m_root);
	std::error_code ec;
	const std::string root = toUtf8(m_root);
	if (m_current.empty() || !fs::is_directory(m_current, ec) || toUtf8(m_current).rfind(root, 0) != 0)
		m_current = m_root;
	m_items.clear();
	EditorAssetManager* assets = editorAssets(context);
	const auto add = [&](const fs::directory_entry& entry) {
		if (entry.path().extension() == ".meta")
			return;
		Item item;
		item.path = entry.path();
		item.directory = entry.is_directory(ec);
		item.name = toUtf8(item.directory ? entry.path().filename() : entry.path().stem());
		if (!item.directory && assets) {
			if (const AssetMetadata* metadata = assets->getRegistry().findByPath(assets->getRegistry().makeRelative(entry.path()))) {
				item.id = metadata->id;
				item.type = metadata->type;
			}
		}
		m_items.push_back(std::move(item));
	};
	if (!m_filter.empty()) {
		// Arama: bütün asset klasöründe, yalnızca dosyalar.
		const std::string filter = toLower(m_filter);
		for (const auto& entry : fs::recursive_directory_iterator(m_root, fs::directory_options::skip_permission_denied, ec)) {
			if (!entry.is_directory(ec) && toLower(toUtf8(entry.path().stem())).find(filter) != std::string::npos)
				add(entry);
		}
	}
	else {
		for (const auto& entry : fs::directory_iterator(m_current, ec))
			add(entry);
	}
	std::sort(m_items.begin(), m_items.end(), [](const Item& a, const Item& b) {
		if (a.directory != b.directory)
			return a.directory;
		return toLower(a.name) < toLower(b.name);
	});
	m_tree = Folder{ m_root, toUtf8(m_root.filename()), toUtf8(m_root), {} };
	scanFolders(m_tree);
	m_dirty = false;
	m_refreshTimer = 0.0f;
}

void ContentBrowserPanel::scanFolders(Folder& folder) {
	std::error_code ec;
	for (const auto& entry : fs::directory_iterator(folder.path, ec)) {
		if (entry.is_directory(ec))
			folder.children.push_back(Folder{ entry.path(), toUtf8(entry.path().filename()), toUtf8(entry.path()), {} });
	}
	std::sort(folder.children.begin(), folder.children.end(), [](const Folder& a, const Folder& b) { return a.path < b.path; });
	for (Folder& child : folder.children)
		scanFolders(child);
}

void ContentBrowserPanel::registerFile(EditorContext& context, const fs::path& path, bool select) {
	EditorAssetManager* assets = editorAssets(context);
	if (!assets)
		return;
	if (const AssetMetadata* metadata = assets->getRegistry().onFileAdded(path); metadata && select)
		context.selection.selectAsset(metadata->id);
	m_selectedPath = path;
	m_dirty = true;
}

fs::path ContentBrowserPanel::uniquePath(const fs::path& folder, const std::string& stem, const std::string& extension) const {
	std::error_code ec;
	fs::path path = folder / fromUtf8(stem + extension);
	for (int i = 1; fs::exists(path, ec) && i < 1000; ++i)
		path = folder / fromUtf8(stem + " " + std::to_string(i) + extension);
	return path;
}

bool ContentBrowserPanel::movePath(EditorContext& context, const fs::path& from, const fs::path& to) {
	std::error_code ec;
	if (from == to || fs::exists(to, ec)) {
		if (from != to)
			CATALYST_WARN("Taşınamadı: '{0}' zaten var.", toUtf8(to.filename()));
		return false;
	}
	const bool directory = fs::is_directory(from, ec);
	fs::rename(from, to, ec);
	if (ec) {
		CATALYST_ERROR("Taşınamadı ({0}): {1}", toUtf8(from.filename()), ec.message());
		return false;
	}
	if (fs::exists(metaOf(from), ec))
		fs::rename(metaOf(from), metaOf(to), ec);
	// Registry hemen güncellenir (dosya izleyicisinin olayları sonra gelir; aynı sonucu verir). Kimlik değişmez.
	if (EditorAssetManager* assets = editorAssets(context)) {
		if (directory) {
			assets->getRegistry().scan(m_root);
		}
		else {
			assets->getRegistry().onFileRemoved(from);
			assets->getRegistry().onFileAdded(to);
		}
	}
	if (m_current == from)
		m_current = to;
	m_selectedPath = to;
	m_dirty = true;
	return true;
}

// --- Oluştur ---

void ContentBrowserPanel::beginRename(const Item& item) {
	m_renaming = item.path;
	m_renameBuffer = item.name;
	m_focusRename = true;
}

void ContentBrowserPanel::createFolder(EditorContext& /*context*/) {
	const fs::path path = uniquePath(m_current, "Yeni Klasör", "");
	std::error_code ec;
	fs::create_directory(path, ec);
	m_dirty = true;
	beginRename({ path, toUtf8(path.filename()), true });
}

void ContentBrowserPanel::createMaterial(EditorContext& context) {
	const fs::path path = uniquePath(m_current, "Yeni Materyal", ".cmat");
	std::ofstream(path, std::ios::binary) << MaterialFile::serialize(MaterialDefinition{});
	registerFile(context, path, true);
	beginRename({ path, toUtf8(path.stem()) });
}

void ContentBrowserPanel::createScene(EditorContext& context) {
	const fs::path path = uniquePath(m_current, "Yeni Sahne", ".cscene");
	Scene scene(toUtf8(path.stem()));
	Actions::populateDefaultScene(scene);
	SceneSerializer::save(scene, path);
	registerFile(context, path, true);
	beginRename({ path, toUtf8(path.stem()) });
}

void ContentBrowserPanel::createScript(EditorContext& context) {
	// Unity'deki gibi: tek dosyalık bir Behaviour oluşur ve adı hemen düzenlenir; verilen ad sınıfın adı da olur
	// (bkz. yeniden adlandırma). Kaydedilince editör derler; script "Bileşen ekle" listesinde görünür.
	const fs::path path = uniquePath(m_current, "YeniScript", ".h");
	std::ofstream(path, std::ios::binary) << ScriptProject::makeBehaviourTemplate(ScriptProject::makeClassName(toUtf8(path.stem())));
	registerFile(context, path, false);
	m_selectedPath = path;
	beginRename({ path, toUtf8(path.stem()) });
}

// --- Çizim ---

void ContentBrowserPanel::folderDropTarget(EditorContext& context, const fs::path& folder) {
	if (!ImGui::BeginDragDropTarget())
		return;
	acceptDrops(context, folder);
	ImGui::EndDragDropTarget();
}

void ContentBrowserPanel::acceptDrops(EditorContext& context, const fs::path& folder) {
	// Hiyerarşi'den entity'ler: her biri (alt ağacıyla) bu klasörde bir prefab olur (Unity'deki gibi).
	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::EntityPayload); payload && context.isEditing()) {
		std::vector<UUID> ids(static_cast<size_t>(payload->DataSize) / sizeof(UUID));
		std::memcpy(ids.data(), payload->Data, ids.size() * sizeof(UUID));
		for (const UUID id : ids) {
			const Entity entity = context.editScene->findByID(id);
			bool nested = false;
			for (Entity parent = entity ? entity.getParent() : Entity(); parent; parent = parent.getParent())
				nested |= std::find(ids.begin(), ids.end(), parent.getID()) != ids.end();
			if (entity && !nested)
				Actions::createPrefab(context, entity, folder);
		}
		m_dirty = true;
	}
	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::AssetPayload); payload && payload->DataSize >= static_cast<int>(sizeof(uint64_t))) {
		uint64_t raw = 0;
		std::memcpy(&raw, payload->Data, sizeof(raw));
		EditorAssetManager* assets = editorAssets(context);
		const AssetMetadata* metadata = assets ? assets->getMetadata(UUID(raw)) : nullptr;
		if (metadata && metadata->hasFile()) {
			const fs::path from = assets->getRegistry().getAbsolutePath(*metadata);
			movePath(context, from, folder / from.filename());
		}
	}
}

void ContentBrowserPanel::drawTree(EditorContext& context, const Folder& folder) {
	for (const Folder& child : folder.children) {
		const bool current = child.path == m_current;
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (child.children.empty())
			flags |= ImGuiTreeNodeFlags_Leaf;
		if (current)
			flags |= ImGuiTreeNodeFlags_Selected;
		const bool nodeOpen = ImGui::TreeNodeEx(child.id.c_str(), flags, "%s  %s", current ? ICON_FA_FOLDER_OPEN : ICON_FA_FOLDER, child.name.c_str());
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			m_current = child.path;
			m_filter.clear();
			m_dirty = true;
		}
		folderDropTarget(context, child.path);
		if (nodeOpen) {
			drawTree(context, child);
			ImGui::TreePop();
		}
	}
}

void ContentBrowserPanel::drawBreadcrumb(EditorContext& context) {
	// Assets > Models > Lantern
	std::vector<fs::path> parts;
	for (fs::path path = m_current; ; path = path.parent_path()) {
		parts.push_back(path);
		if (path == m_root || path == path.parent_path())
			break;
	}
	std::reverse(parts.begin(), parts.end());
	for (size_t i = 0; i < parts.size(); ++i) {
		if (i > 0) {
			ImGui::SameLine(0.0f, 4.0f);
			ImGui::TextDisabled(ICON_FA_CHEVRON_RIGHT);
			ImGui::SameLine(0.0f, 4.0f);
		}
		ImGui::PushID(static_cast<int>(i));
		const std::string label = i == 0 ? std::string(ICON_FA_FOLDER "  ") + toUtf8(m_root.filename()) : toUtf8(parts[i].filename());
		if (ImGui::SmallButton(label.c_str())) {
			m_current = parts[i];
			m_filter.clear();
			m_dirty = true;
		}
		folderDropTarget(context, parts[i]);
		ImGui::PopID();
	}
}

void ContentBrowserPanel::drawItem(EditorContext& context, const Item& item, float tileSize) {
	ImGui::PushID(toUtf8(item.path).c_str());
	const ImVec2 position = ImGui::GetCursorScreenPos();
	const float textHeight = ImGui::GetTextLineHeight();
	const ImVec2 tile(tileSize, tileSize + textHeight + 6.0f);
	ImGui::InvisibleButton("##tile", tile);
	const bool hovered = ImGui::IsItemHovered();
	const bool selected = m_selectedPath == item.path;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (selected || hovered)
		draw->AddRectFilled(position, ImVec2(position.x + tile.x, position.y + tile.y),
			ImGui::GetColorU32(selected ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered), 4.0f);

	// Tık: seç; çift tık: klasöre gir / sahneyi aç
	if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
		m_selectedPath = item.path;
		if (item.id.isValid())
			context.selection.selectAsset(item.id);
	}
	if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		if (item.directory) {
			m_current = item.path;
			m_filter.clear();
			m_dirty = true;
		}
		else if (item.type == AssetType::Scene) {
			context.requestedScene = item.id;
		}
		else if (item.type == AssetType::Prefab) {
			context.requestedPrefab = item.id;
		}
		else if (ScriptProject::isScriptFile(item.path) && context.openScript) {
			context.openScript(item.path, 0, 0);
		}
	}
	// Sürükle: sahneye, Hiyerarşi'ye, Inspector alanlarına ve klasörlere.
	if (item.id.isValid() && ImGui::BeginDragDropSource()) {
		const uint64_t raw = item.id.getValue();
		ImGui::SetDragDropPayload(Gui::AssetPayload, &raw, sizeof(raw));
		ImGui::Text("%s  %s", typeIcon(item.type, false), item.name.c_str());
		ImGui::EndDragDropSource();
	}
	if (item.directory)
		folderDropTarget(context, item.path);

	if (ImGui::BeginPopupContextItem("##itemMenu")) {
		if (ImGui::MenuItem(ICON_FA_PEN "  Yeniden adlandır", "F2"))
			beginRename(item);
		if (ImGui::MenuItem(ICON_FA_TRASH "  Sil")) {
			m_pendingDelete = item.path;
			m_openDeleteModal = true;
		}
		ImGui::Separator();
		if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Explorer'da göster"))
			revealInExplorer(item.path);
		ImGui::EndPopup();
	}

	// Önizleme: texture'ın kendisi, materyal/mesh/model için çizilmiş önizleme, diğerlerinde ikon.
	const float padding = 6.0f;
	const ImVec2 imageMin(position.x + padding, position.y + padding);
	const ImVec2 imageMax(position.x + tileSize - padding, position.y + tileSize - padding);
	RHI::TextureHandle preview;
	float aspect = 1.0f;
	if (item.type == AssetType::Texture) {
		if (const TextureAsset* texture = context.assets->getTexture(item.id); texture && texture->height > 0) {
			preview = texture->texture;
			aspect = static_cast<float>(texture->width) / static_cast<float>(texture->height);
		}
	}
	else if (item.type == AssetType::Material || item.type == AssetType::Mesh || item.type == AssetType::Model) {
		preview = m_thumbnails.get(context, item.id);
	}
	if (preview.isValid()) {
		ImVec2 min = imageMin, max = imageMax;
		const float width = max.x - min.x, height = max.y - min.y;
		if (aspect > 1.0f) {
			const float h = width / aspect;
			min.y += (height - h) * 0.5f;
			max.y = min.y + h;
		}
		else if (aspect < 1.0f) {
			const float w = height * aspect;
			min.x += (width - w) * 0.5f;
			max.x = min.x + w;
		}
		draw->AddImageRounded(Catalyst::UI::textureRef(preview), min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 3.0f);
	}
	else {
		const char* icon = !item.directory && ScriptProject::isScriptFile(item.path) ? ICON_FA_FILE_CODE : typeIcon(item.type, item.directory);
		const float iconSize = tileSize * 0.45f;
		const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(iconSize, FLT_MAX, 0.0f, icon);
		const ImU32 color = item.directory ? IM_COL32(230, 190, 90, 255) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
		draw->AddText(ImGui::GetFont(), iconSize, ImVec2(position.x + (tileSize - size.x) * 0.5f, position.y + (tileSize - size.y) * 0.5f), color, icon);
	}

	// Ad (sığmazsa kırpılır) ya da yerinde yeniden adlandırma
	const ImVec2 textPosition(position.x + 4.0f, position.y + tileSize);
	if (m_renaming == item.path) {
		ImGui::SetCursorScreenPos(textPosition);
		ImGui::SetNextItemWidth(tileSize - 8.0f);
		if (m_focusRename) {
			ImGui::SetKeyboardFocusHere();
			m_focusRename = false;
		}
		const bool done = Gui::inputText("##rename", m_renameBuffer, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		if (done || ImGui::IsItemDeactivated()) {
			if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !m_renameBuffer.empty() && m_renameBuffer != item.name
				&& m_renameBuffer.find_first_of("\\/:*?\"<>|") == std::string::npos) {
				fs::path target = item.path.parent_path() / fromUtf8(m_renameBuffer);
				if (!item.directory)
					target += item.path.extension();
				// Henüz düzenlenmemiş yeni bir script: sınıfın adı da yeni dosya adı olur.
				bool freshScript = false;
				if (!item.directory && ScriptProject::isScriptFile(item.path)) {
					std::ifstream file(item.path, std::ios::binary);
					const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
					freshScript = content == ScriptProject::makeBehaviourTemplate(ScriptProject::makeClassName(item.name));
				}
				if (movePath(context, item.path, target) && freshScript)
					std::ofstream(target, std::ios::binary) << ScriptProject::makeBehaviourTemplate(ScriptProject::makeClassName(toUtf8(target.stem())));
			}
			m_renaming.clear();
		}
	}
	else {
		const ImVec2 textSize = ImGui::CalcTextSize(item.name.c_str());
		const float x = textSize.x < tileSize - 8.0f ? position.x + (tileSize - textSize.x) * 0.5f : textPosition.x;
		draw->PushClipRect(ImVec2(position.x + 2.0f, position.y), ImVec2(position.x + tileSize - 2.0f, position.y + tile.y), true);
		draw->AddText(ImVec2(x, textPosition.y), ImGui::GetColorU32(ImGuiCol_Text), item.name.c_str());
		draw->PopClipRect();
		if (hovered && textSize.x >= tileSize - 8.0f)
			ImGui::SetTooltip("%s", item.name.c_str());
	}
	ImGui::PopID();
}

void ContentBrowserPanel::drawGrid(EditorContext& context) {
	const float spacing = 6.0f;
	const float available = ImGui::GetContentRegionAvail().x;
	const int columns = std::max(1, static_cast<int>((available + spacing) / (m_tileSize + spacing)));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, spacing));
	for (size_t i = 0; i < m_items.size(); ++i) {
		if (i % static_cast<size_t>(columns) != 0)
			ImGui::SameLine();
		drawItem(context, m_items[i], m_tileSize);
	}
	ImGui::PopStyleVar();
	if (m_items.empty())
		ImGui::TextDisabled(m_filter.empty() ? "Klasör boş. Sağ tık > Oluştur, ya da Explorer'dan dosya kopyalayın." : "Eşleşen asset yok.");
}

void ContentBrowserPanel::drawCreateMenu(EditorContext& context) {
	if (ImGui::MenuItem(ICON_FA_FOLDER_PLUS "  Klasör"))
		createFolder(context);
	if (ImGui::MenuItem(ICON_FA_PALETTE "  Materyal"))
		createMaterial(context);
	if (ImGui::MenuItem(ICON_FA_MOUNTAIN_SUN "  Sahne"))
		createScene(context);
	if (ImGui::MenuItem(ICON_FA_CODE "  Script (C++)"))
		createScript(context);
}

void ContentBrowserPanel::drawModals(EditorContext& context) {
	if (m_openDeleteModal) {
		ImGui::OpenPopup("Sil?");
		m_openDeleteModal = false;
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal("Sil?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::Text(ICON_FA_TRASH "  '%s' Geri Dönüşüm Kutusu'na gönderilecek.", toUtf8(m_pendingDelete.filename()).c_str());
		ImGui::TextDisabled("Bu asset'i kullanan sahnelerde referans 'bulunamadı' olur; dosya geri yüklenirse düzelir.");
		ImGui::Spacing();
		if (ImGui::Button(ICON_FA_TRASH "  Sil", ImVec2(120.0f, 0.0f))) {
			std::error_code ec;
			const bool directory = fs::is_directory(m_pendingDelete, ec);
			if (moveToRecycleBin(m_pendingDelete)) {
				if (EditorAssetManager* assets = editorAssets(context)) {
					if (directory)
						assets->getRegistry().scan(m_root);
					else
						assets->getRegistry().onFileRemoved(m_pendingDelete);
				}
				if (m_current == m_pendingDelete)
					m_current = m_pendingDelete.parent_path();
				context.selection.selectAsset(UUID::invalid());
				m_dirty = true;
			}
			else {
				CATALYST_ERROR("Silinemedi: {0}", toUtf8(m_pendingDelete));
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("İptal", ImVec2(120.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void ContentBrowserPanel::onImGuiRender(EditorContext& context) {
	if (!open)
		return;
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	// Liste ve klasör ağacı yalnızca bir şey değişince (bir işlemden sonra ya da asset klasöründe, Explorer'dan yapılanlar
	// dahil) diskten okunur. Klasör izlenemiyorsa iki saniyede bir.
	if (m_watcher && m_watcher->isValid()) {
		if (!m_watcher->poll().empty())
			m_dirty = true;
	}
	else if ((m_refreshTimer += ImGui::GetIO().DeltaTime) > 2.0f) {
		m_dirty = true;
	}
	if (m_dirty)
		refresh(context);
	context.assetFolder = m_current;

	// Araç çubuğu: oluştur, yol, arama, boyut
	if (ImGui::Button(ICON_FA_PLUS))
		ImGui::OpenPopup("##createMenu");
	if (ImGui::BeginPopup("##createMenu")) {
		drawCreateMenu(context);
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	drawBreadcrumb(context);
	ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f, ImGui::GetWindowWidth() - 330.0f));
	ImGui::SetNextItemWidth(200.0f);
	if (Gui::inputText("##filter", m_filter))
		m_dirty = true;
	if (m_filter.empty() && !ImGui::IsItemActive()) {
		const ImVec2 min = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + ImGui::GetStyle().FramePadding.x, min.y + ImGui::GetStyle().FramePadding.y),
			ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_FA_MAGNIFYING_GLASS "  Ara");
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(90.0f);
	ImGui::SliderFloat("##size", &m_tileSize, 56.0f, 160.0f, "%.0f px");
	ImGui::Separator();

	if (ImGui::BeginTable("##browser", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
		ImGui::TableSetupColumn("ağaç", ImGuiTableColumnFlags_WidthFixed, 200.0f);
		ImGui::TableSetupColumn("içerik", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::BeginChild("##tree");
		ImGuiTreeNodeFlags rootFlags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (m_current == m_root)
			rootFlags |= ImGuiTreeNodeFlags_Selected;
		const bool rootOpen = ImGui::TreeNodeEx("##root", rootFlags, ICON_FA_FOLDER_OPEN "  %s", m_tree.name.c_str());
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			m_current = m_root;
			m_filter.clear();
			m_dirty = true;
		}
		folderDropTarget(context, m_root);
		if (rootOpen) {
			drawTree(context, m_tree);
			ImGui::TreePop();
		}
		ImGui::EndChild();

		ImGui::TableSetColumnIndex(1);
		ImGui::BeginChild("##grid");
		drawGrid(context);
		// Izgaranın boş alanına bırakma: açık klasöre (Hiyerarşi'den entity -> prefab, asset taşıma)
		if (ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->Rect(), ImGui::GetID("##gridDrop"))) {
			acceptDrops(context, m_current);
			ImGui::EndDragDropTarget();
		}
		// Boş alana tık: seçimi temizle; sağ tık: oluştur
		if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
			m_selectedPath.clear();
		if (ImGui::BeginPopupContextWindow("##gridMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
			if (ImGui::BeginMenu(ICON_FA_PLUS "  Oluştur")) {
				drawCreateMenu(context);
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Explorer'da göster"))
				revealInExplorer(m_current);
			ImGui::EndPopup();
		}
		ImGui::EndChild();
		ImGui::EndTable();
	}
	// F2: seçili öğeyi yeniden adlandır (panel odaktayken)
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_F2, false) && !m_selectedPath.empty()) {
		for (const Item& item : m_items) {
			if (item.path == m_selectedPath)
				beginRename(item);
		}
	}
	drawModals(context);
	ImGui::End();
}
