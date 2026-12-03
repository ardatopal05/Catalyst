#include "Panels/HierarchyPanel.h"
#include "Commands/SceneCommands.h"
#include "EditorActions.h"
#include "EditorContext.h"
#include "Scene/Prefab.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstring>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	const char* entityIcon(Entity entity) {
		if (entity.hasComponent<Canvas>())
			return ICON_FA_DISPLAY;
		if (entity.hasComponent<UIButton>())
			return ICON_FA_HAND_POINTER;
		if (entity.hasComponent<UIText>())
			return ICON_FA_FONT;
		if (entity.hasComponent<UIImage>())
			return ICON_FA_IMAGE;
		if (entity.hasComponent<RectTransform>())
			return ICON_FA_CROP_SIMPLE;
		if (entity.hasComponent<Camera>())
			return ICON_FA_VIDEO;
		if (const Light* light = entity.getComponent<Light>())
			return light->type == LightType::Directional ? ICON_FA_SUN : ICON_FA_LIGHTBULB;
		if (entity.hasComponent<Animator>())
			return ICON_FA_PERSON_RUNNING;
		if (entity.hasComponent<SkinnedMeshRenderer>())
			return ICON_FA_PERSON;
		if (entity.hasComponent<MeshRenderer>())
			return ICON_FA_CUBE;
		if (entity.hasComponent<AudioSource>())
			return ICON_FA_VOLUME_HIGH;
		return entity.getChildCount() > 0 ? ICON_FA_LAYER_GROUP : ICON_FA_CIRCLE_DOT;
	}

	std::string toLower(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	bool isUnder(Entity entity, const std::vector<UUID>& ancestors) {
		for (Entity current = entity; current; current = current.getParent()) {
			if (std::find(ancestors.begin(), ancestors.end(), current.getID()) != ancestors.end())
				return true;
		}
		return false;
	}
}

void HierarchyPanel::beginRename(EditorContext& context) {
	if (!context.isEditing())
		return;
	if (const Entity entity = context.getPrimarySelection()) {
		m_renaming = entity.getID();
		m_renameBuffer = entity.getName();
		m_focusRename = true;
	}
}

void HierarchyPanel::onImGuiRender(EditorContext& context) {
	if (!open)
		return;
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	Scene& scene = context.getActiveScene();
	m_revealSelection = context.selection.getVersion() != m_selectionVersion;
	m_selectionVersion = context.selection.getVersion();

	// Arama + oluştur düğmesi
	if (ImGui::Button(ICON_FA_PLUS))
		ImGui::OpenPopup("##create");
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Oluştur");
	if (ImGui::BeginPopup("##create")) {
		Actions::drawCreateMenuItems(context);
		ImGui::EndPopup();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	Gui::inputText(ICON_FA_MAGNIFYING_GLASS "##search", m_filter, ImGuiInputTextFlags_None);
	if (m_filter.empty() && !ImGui::IsItemActive()) {
		const ImVec2 min = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + ImGui::GetStyle().FramePadding.x, min.y + ImGui::GetStyle().FramePadding.y),
			ImGui::GetColorU32(ImGuiCol_TextDisabled), ICON_FA_MAGNIFYING_GLASS "  Ara");
	}
	ImGui::Separator();

	ImGui::BeginChild("##tree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
	// Sahnenin adı (kökler buraya bırakılabilir)
	const std::string sceneLabel = std::string(ICON_FA_MOUNTAIN_SUN "  ") + scene.getName() + (context.playState == PlayState::Simulate ? "  (simulate)" : context.isPlaying() ? "  (oynatılıyor)" : "");
	ImGui::TextDisabled("%s", sceneLabel.c_str());

	m_visible.clear();
	if (!m_filter.empty()) {
		// Arama: eşleşenler düz liste halinde (Unity'deki gibi).
		const std::string filter = toLower(m_filter);
		std::vector<Entity> stack = scene.getRootEntities();
		std::reverse(stack.begin(), stack.end());
		while (!stack.empty()) {
			const Entity entity = stack.back();
			stack.pop_back();
			if (toLower(entity.getName()).find(filter) != std::string::npos)
				drawEntity(context, entity);
			std::vector<Entity> children = entity.getChildren();
			stack.insert(stack.end(), children.rbegin(), children.rend());
		}
	}
	else {
		for (const Entity root : scene.getRootEntities())
			drawEntity(context, root);
	}
	m_lastVisible = m_visible;

	// Boş alan: köke bırakma, seçimi temizleme, sağ tık ile oluşturma.
	const ImVec2 remaining = ImGui::GetContentRegionAvail();
	ImGui::InvisibleButton("##empty", ImVec2(std::max(remaining.x, 1.0f), std::max(remaining.y, ImGui::GetFrameHeight())),
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
	if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
		context.selection.clear();
	// Boş alanın kendisi bir öğe (düğme): sağ tık menüsü ona bağlı (pencere menüsü öğelerin üzerinde açılmazdı).
	ImGui::OpenPopupOnItemClick("##windowMenu", ImGuiPopupFlags_MouseButtonRight);
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::EntityPayload)) {
			Drop drop;
			drop.entities.resize(static_cast<size_t>(payload->DataSize) / sizeof(uint64_t));
			std::memcpy(drop.entities.data(), payload->Data, drop.entities.size() * sizeof(uint64_t));
			m_drop = std::move(drop);
		}
		// Proje panelinden model / mesh: sahnenin köküne eklenir.
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::AssetPayload); payload && context.isEditing() && context.assets) {
			uint64_t raw = 0;
			std::memcpy(&raw, payload->Data, sizeof(raw));
			if (const AssetMetadata* metadata = context.assets->getMetadata(UUID(raw))) {
				Entity created;
				if (metadata->type == AssetType::Prefab) {
					Actions::instantiatePrefab(context, metadata->id);	// komutu kendisi
				}
				else if (metadata->type == AssetType::Model) {
					created = instantiateModel(*context.assets, *context.editScene, metadata->id);
				}
				else if (metadata->type == AssetType::Mesh) {
					created = context.editScene->createEntity(metadata->name);
					created.addComponent<MeshRenderer>().mesh = Mesh(metadata->id);
				}
				else if (metadata->type == AssetType::AudioClip) {
					Actions::createAudioSource(context, metadata->id);	// komutu kendisi
				}
				if (created)
					context.execute(EntityPresenceCommand::created("Ekle: " + metadata->name, { created }));
			}
		}
		ImGui::EndDragDropTarget();
	}
	if (ImGui::BeginPopup("##windowMenu")) {
		Actions::drawCreateMenuItems(context);
		ImGui::Separator();
		if (ImGui::MenuItem(ICON_FA_PASTE "  Yapıştır", "Ctrl+V", false, Actions::canPaste(context)))
			Actions::paste(context);
		ImGui::EndPopup();
	}
	ImGui::EndChild();

	// Bırakılan entity'ler ağaç çizildikten sonra taşınır. Bir prefab örneğinin parçası (kökü değil) taşınamaz: yeri
	// prefab'dan gelir (önce bağlantı koparılır ya da prefab düzenlenir).
	if (m_drop) {
		std::vector<UUID> movable;
		for (const UUID id : m_drop->entities) {
			const Entity entity = context.editScene->findByID(id);
			if (entity && PrefabUtility::isPartOfInstance(entity) && !PrefabUtility::isInstanceRoot(entity))
				CATALYST_WARN("'{0}' bir prefab örneğinin parçası: yeri değiştirilemez (prefab'ı düzenleyin ya da bağlantıyı koparın).", entity.getName());
			else
				movable.push_back(id);
		}
		if (context.isEditing() && !movable.empty())
			context.execute(std::make_unique<ReparentCommand>(movable, m_drop->parent, m_drop->index));
		m_drop.reset();
	}
	ImGui::End();
}

void HierarchyPanel::drawEntity(EditorContext& context, Entity entity) {
	const UUID id = entity.getID();
	m_visible.push_back(id);
	const bool filtering = !m_filter.empty();
	const bool hasChildren = entity.getChildCount() > 0 && !filtering;
	const bool selected = context.selection.isSelected(id);

	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
	if (!hasChildren)
		flags |= ImGuiTreeNodeFlags_Leaf;
	if (selected)
		flags |= ImGuiTreeNodeFlags_Selected;

	ImGui::PushID(static_cast<int>(id.getValue() & 0x7FFFFFFF));
	ImGui::PushID(static_cast<int>(id.getValue() >> 32));
	// Seçim değişince seçili entity'lerin dalları açılır (sahnede tıklanarak seçilen nesne görünsün).
	if (hasChildren && m_revealSelection) {
		for (const UUID selectedID : context.selection.getEntities()) {
			const Entity selectedEntity = context.getActiveScene().findByID(selectedID);
			if (selectedEntity && selectedEntity != entity && isUnder(selectedEntity, { id })) {
				ImGui::SetNextItemOpen(true);
				break;
			}
		}
	}
	const bool inactive = !entity.isActiveInHierarchy();
	// Prefab örnekleri mavi (pasifse soluk mavi), prefab'ı bulunamayanlar kırmızı.
	const bool prefab = PrefabUtility::isPartOfInstance(entity);
	const bool missing = SceneHost::getRegistry(*entity.getScene()).all_of<MissingPrefabComponent>(SceneHost::getHandle(entity));
	const bool colored = inactive || prefab || missing;
	if (missing)
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.42f, 1.0f));
	else if (prefab)
		ImGui::PushStyleColor(ImGuiCol_Text, inactive ? ImVec4(0.32f, 0.45f, 0.6f, 1.0f) : Gui::PrefabColor);
	else if (inactive)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	const bool renaming = m_renaming == id;
	const std::string label = std::string(entityIcon(entity)) + "  " + (renaming ? std::string() : entity.getName());
	const bool nodeOpen = ImGui::TreeNodeEx("##node", flags, "%s", label.c_str());
	if (colored)
		ImGui::PopStyleColor();

	handleClick(context, entity);
	dragDrop(context, entity);
	drawContextMenu(context, entity);

	if (renaming) {
		// Satırın üstünde yerinde düzenleme.
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-FLT_MIN);
		if (m_focusRename) {
			ImGui::SetKeyboardFocusHere();
			m_focusRename = false;
		}
		const bool done = Gui::inputText("##rename", m_renameBuffer, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		if (done || ImGui::IsItemDeactivated()) {
			if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !m_renameBuffer.empty() && m_renameBuffer != entity.getName() && context.isEditing()) {
				EntityHeader before = EntityHeader::capture(entity);
				EntityHeader after = before;
				after.name = m_renameBuffer;
				context.execute(std::make_unique<EntityHeaderCommand>("Yeniden adlandır", id, before, after));
			}
			m_renaming = UUID::invalid();
		}
	}

	if (nodeOpen) {
		if (hasChildren) {
			for (const Entity child : entity.getChildren())
				drawEntity(context, child);
		}
		ImGui::TreePop();
	}
	ImGui::PopID();
	ImGui::PopID();
}

void HierarchyPanel::handleClick(EditorContext& context, Entity entity) {
	const UUID id = entity.getID();
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		context.selection.select(id);
		context.focusRequested = true;
		return;
	}
	// Tıklama bırakılınca seçilir: sürüklemeye başlanırsa seçim değişmez.
	if (!ImGui::IsItemHovered() || !ImGui::IsMouseReleased(ImGuiMouseButton_Left) || ImGui::IsItemToggledOpen()
		|| ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x * ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x
		+ ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y * ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).y > 16.0f)
		return;
	const ImGuiIO& io = ImGui::GetIO();
	if (io.KeyCtrl) {
		context.selection.toggle(id);
		m_rangeAnchor = id;
	}
	else if (io.KeyShift && m_rangeAnchor.isValid()) {
		const auto anchor = std::find(m_lastVisible.begin(), m_lastVisible.end(), m_rangeAnchor);
		const auto target = std::find(m_lastVisible.begin(), m_lastVisible.end(), id);
		if (anchor != m_lastVisible.end() && target != m_lastVisible.end()) {
			std::vector<UUID> range(std::min(anchor, target), std::max(anchor, target) + 1);
			context.selection.setEntities(std::move(range));
		}
	}
	else {
		context.selection.select(id);
		m_rangeAnchor = id;
	}
}

void HierarchyPanel::dragDrop(EditorContext& context, Entity entity) {
	const UUID id = entity.getID();
	if (context.isEditing() && ImGui::BeginDragDropSource()) {
		// Seçili bir satır sürüklenirse bütün seçim, değilse yalnızca o satır.
		std::vector<UUID> dragged = context.selection.isSelected(id) ? context.selection.getEntities() : std::vector<UUID>{ id };
		ImGui::SetDragDropPayload(Gui::EntityPayload, dragged.data(), dragged.size() * sizeof(UUID));
		if (dragged.size() == 1)
			ImGui::Text("%s  %s", entityIcon(entity), entity.getName().c_str());
		else
			ImGui::Text(ICON_FA_LAYER_GROUP "  %zu entity", dragged.size());
		ImGui::EndDragDropSource();
	}
	if (!ImGui::BeginDragDropTarget())
		return;
	// Satırın üst çeyreği: önüne, alt çeyreği: arkasına (kardeş), ortası: çocuğu olarak.
	const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
	const float y = ImGui::GetMousePos().y;
	const float height = max.y - min.y;
	enum class Zone { Before, Inside, After } zone = Zone::Inside;
	if (y < min.y + height * 0.25f)
		zone = Zone::Before;
	else if (y > max.y - height * 0.25f && !(entity.getChildCount() > 0 && ImGui::TreeNodeGetOpen(ImGui::GetItemID())))
		zone = Zone::After;

	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::EntityPayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect)) {
		std::vector<UUID> dragged(static_cast<size_t>(payload->DataSize) / sizeof(UUID));
		std::memcpy(dragged.data(), payload->Data, dragged.size() * sizeof(UUID));
		// Bir entity kendi altına (ya da altındakilerden birinin altına) taşınamaz.
		bool allowed = false;
		if (zone == Zone::Inside) {
			allowed = !isUnder(entity, dragged);
		}
		else {
			const Entity parent = entity.getParent();
			allowed = !isUnder(parent, dragged) && std::find(dragged.begin(), dragged.end(), id) == dragged.end();
		}
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 color = ImGui::GetColorU32(allowed ? ImGuiCol_DragDropTarget : ImGuiCol_TextDisabled);
		if (zone == Zone::Inside)
			draw->AddRect(min, max, color, 2.0f, 2.0f);
		else
			draw->AddLine(ImVec2(min.x, zone == Zone::Before ? min.y : max.y), ImVec2(max.x, zone == Zone::Before ? min.y : max.y), color, 2.0f);
		if (payload->IsDelivery() && allowed) {
			Drop drop;
			drop.entities = std::move(dragged);
			if (zone == Zone::Inside) {
				drop.parent = id;
			}
			else {
				const Entity parent = entity.getParent();
				drop.parent = parent ? parent.getID() : UUID::invalid();
				size_t index = SceneHost::getSiblingIndex(entity) + (zone == Zone::After ? 1 : 0);
				// Aynı parent'ın altında aşağı taşınan entity listeden çıkınca hedef bir yukarı kayar.
				if (drop.entities.size() == 1) {
					const Entity moved = context.editScene->findByID(drop.entities.front());
					if (moved && moved.getParent() == parent && SceneHost::getSiblingIndex(moved) < index)
						--index;
				}
				drop.index = index;
			}
			m_drop = std::move(drop);
		}
	}
	ImGui::EndDragDropTarget();
}

void HierarchyPanel::drawContextMenu(EditorContext& context, Entity entity) {
	if (!ImGui::BeginPopupContextItem("##entityMenu"))
		return;
	if (!context.selection.isSelected(entity.getID()))
		context.selection.select(entity.getID());
	const bool editing = context.isEditing();
	if (ImGui::MenuItem(ICON_FA_PEN "  Yeniden adlandır", "F2", false, editing))
		beginRename(context);
	if (ImGui::MenuItem(ICON_FA_CLONE "  Çoğalt", "Ctrl+D", false, editing))
		Actions::duplicateSelection(context);
	if (ImGui::MenuItem(ICON_FA_COPY "  Kopyala", "Ctrl+C"))
		Actions::copySelection(context);
	if (ImGui::MenuItem(ICON_FA_PASTE "  Yapıştır", "Ctrl+V", false, Actions::canPaste(context)))
		Actions::paste(context);
	if (ImGui::MenuItem(ICON_FA_TRASH "  Sil", "Delete", false, editing))
		Actions::deleteSelection(context);
	ImGui::Separator();
	if (ImGui::MenuItem(ICON_FA_LOCATION_CROSSHAIRS "  Odaklan", "F"))
		context.focusRequested = true;
	ImGui::Separator();
	if (ImGui::MenuItem(ICON_FA_CUBE "  Prefab oluştur", nullptr, false, editing))
		Actions::createPrefab(context, entity);
	if (PrefabUtility::isPartOfInstance(entity)) {
		const UUID prefab = PrefabUtility::getPrefab(entity);
		if (ImGui::MenuItem(ICON_FA_UP_RIGHT_FROM_SQUARE "  Prefab'ı aç", nullptr, false, editing))
			context.requestedPrefab = prefab;
		if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Prefab'ı Proje'de seç"))
			context.selection.selectAsset(prefab);
		if (ImGui::MenuItem(ICON_FA_UPLOAD "  Değişiklikleri prefab'a uygula", nullptr, false, editing))
			Actions::applyPrefab(context, entity);
		if (ImGui::MenuItem(ICON_FA_ROTATE_LEFT "  Prefab'a geri dön", nullptr, false, editing))
			Actions::revertPrefab(context, entity);
		if (ImGui::MenuItem(ICON_FA_LINK_SLASH "  Prefab bağlantısını kopar", nullptr, false, editing))
			Actions::unpackPrefab(context, entity);
	}
	if (ImGui::BeginMenu(ICON_FA_CIRCLE_PLUS "  Çocuk oluştur", editing)) {
		Actions::drawCreateMenuItems(context, entity);
		ImGui::EndMenu();
	}
	ImGui::EndPopup();
}
