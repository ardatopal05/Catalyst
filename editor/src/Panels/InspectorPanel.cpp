#include "Panels/InspectorPanel.h"
#include "ThumbnailRenderer.h"
#include "EditorActions.h"
#include "EditorContext.h"
#include "Asset/EditorAssetManager.h"
#include "Animation/AnimationClipData.h"
#include "Audio/AudioClipData.h"
#include "Audio/AudioEngine.h"
#include "Core/Input/GameInput.h"
#include "GameUI/FontAtlas.h"
#include "GameUI/UISystem.h"
#include "Physics/PhysicsSettings.h"
#include "Scene/Prefab.h"
#include "UI/EditorUI.h"
#include "UI/DebugPanels.h"
#include "UI/ImGuiTextures.h"
#include "Renderer/SceneRenderer.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	const char* componentIcon(std::string_view type) {
		if (type == "Transform") return ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT;
		if (type == "Camera") return ICON_FA_VIDEO;
		if (type == "Light") return ICON_FA_LIGHTBULB;
		if (type == "MeshRenderer") return ICON_FA_CUBE;
		if (type == "RigidBody") return ICON_FA_WEIGHT_HANGING;
		if (type == "BoxCollider") return ICON_FA_VECTOR_SQUARE;
		if (type == "SphereCollider") return ICON_FA_CIRCLE;
		if (type == "CapsuleCollider") return ICON_FA_CAPSULES;
		if (type == "MeshCollider") return ICON_FA_DRAW_POLYGON;
		if (type == "AudioSource") return ICON_FA_VOLUME_HIGH;
		if (type == "AudioListener") return ICON_FA_EAR_LISTEN;
		if (type == "SkinnedMeshRenderer") return ICON_FA_PERSON;
		if (type == "Animator") return ICON_FA_PERSON_RUNNING;
		if (type == "Canvas") return ICON_FA_DISPLAY;
		if (type == "RectTransform") return ICON_FA_CROP_SIMPLE;
		if (type == "UIImage") return ICON_FA_IMAGE;
		if (type == "UIText") return ICON_FA_FONT;
		if (type == "UIButton") return ICON_FA_HAND_POINTER;
		return ICON_FA_CODE;	// script
	}

	const char* assetIcon(AssetType type) {
		switch (type) {
		case AssetType::Texture: return ICON_FA_IMAGE;
		case AssetType::Material: return ICON_FA_PALETTE;
		case AssetType::Model: return ICON_FA_CUBES;
		case AssetType::Scene: return ICON_FA_MOUNTAIN_SUN;
		case AssetType::Prefab: return ICON_FA_CUBE;
		case AssetType::AudioClip: return ICON_FA_FILE_AUDIO;
		case AssetType::AnimationClip: return ICON_FA_PERSON_RUNNING;
		case AssetType::Font: return ICON_FA_FONT;
		default: return ICON_FA_FILE;
		}
	}

	// "0.42 sn" ya da "1:05.3"
	std::string formatDuration(float seconds) {
		if (seconds < 10.0f)
			return std::format("{:.2f} sn", seconds);
		const int minutes = static_cast<int>(seconds / 60.0f);
		return std::format("{}:{:04.1f}", minutes, seconds - static_cast<float>(minutes) * 60.0f);
	}

	std::string formatBytes(size_t bytes) {
		if (bytes < 1024 * 1024)
			return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
		return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
	}

	// Ses dosyasının dalga formu (en yüksek seviyesine göre: kısık seslerin de şekli görünsün); çalan önizlemenin konumu
	// dikey çizgiyle.
	void drawWaveform(const AudioClipData& clip, float playhead) {
		const float width = std::max(ImGui::GetContentRegionAvail().x, 50.0f);
		const float height = 64.0f;
		ImGui::Dummy(ImVec2(width, height));
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.0f);
		const float middle = (min.y + max.y) * 0.5f;
		const ImU32 color = ImGui::GetColorU32(ImVec4(0.45f, 0.72f, 1.0f, 0.9f));
		const size_t count = clip.waveform.size();
		const float peak = count > 0 ? *std::max_element(clip.waveform.begin(), clip.waveform.end()) : 0.0f;
		const float scale = peak > 1.0e-4f ? 1.0f / peak : 1.0f;
		for (size_t i = 0; i < count; ++i) {
			const float x = min.x + (static_cast<float>(i) + 0.5f) * width / static_cast<float>(count);
			const float extent = std::max(clip.waveform[i] * scale * (height * 0.5f - 2.0f), 0.5f);
			draw->AddLine(ImVec2(x, middle - extent), ImVec2(x, middle + extent), color, std::max(width / static_cast<float>(count), 1.0f));
		}
		if (playhead >= 0.0f && clip.getLength() > 0.0f) {
			const float x = min.x + std::clamp(playhead / clip.getLength(), 0.0f, 1.0f) * width;
			draw->AddLine(ImVec2(x, min.y), ImVec2(x, max.y), ImGui::GetColorU32(ImVec4(1.0f, 0.62f, 0.15f, 1.0f)), 2.0f);
		}
	}

	std::string componentKey(Entity entity, const ComponentRef& component) {
		return std::format("{:016X}:{}:{}:{}", entity.getID().getValue(), component.type, component.behaviour, component.index);
	}

	// Bir bileşenin varsayılan değerleri (Sıfırla): geçici bir sahnede yeni bir tane oluşturulur.
	std::string defaultComponentData(const ComponentRef& component) {
		Scene scratch("scratch");
		const Entity entity = scratch.createEntity();
		ComponentRef ref = component;
		if (component.behaviour) {
			const Detail::BehaviourType* type = ComponentRegistry::findBehaviourType(component.type);
			if (!type)
				return {};
			SceneHost::addBehaviour(entity, *type);
			ref.index = 0;
		}
		else if (const ComponentType* type = ComponentRegistry::find(component.type)) {
			type->add(SceneHost::getRegistry(scratch), SceneHost::getHandle(entity));
		}
		return captureComponent(entity, ref);
	}

	std::string toLower(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	EditResult drawNamedField(const Reflection::TypeInfo& type, void* object, const char* name, const FieldContext& fields) {
		if (const Reflection::FieldInfo* field = type.findField(name))
			return drawField(*field, object, fields);
		return {};
	}

	// Arayüz öğesinde Transform yerine RectTransform gösterilir (dünyadaki canvas'ın kendisi hariç: onun yeri Transform'da).
	bool hidesTransform(Entity entity) {
		if (!entity.hasComponent<RectTransform>())
			return false;
		const Canvas* canvas = entity.getComponent<Canvas>();
		return !canvas || canvas->renderMode == CanvasRenderMode::ScreenSpace;
	}

	// Hazır yerleşim düğmesinin küçük resmi: parent (çerçeve) ve öğenin yapıştığı yer.
	bool anchorPresetButton(int row, int column, bool selected) {
		const float size = ImGui::GetFrameHeight() * 1.6f;
		const bool clicked = ImGui::InvisibleButton("##preset", ImVec2(size, size));
		const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const bool hovered = ImGui::IsItemHovered();
		draw->AddRectFilled(min, max, ImGui::GetColorU32(selected ? ImGuiCol_HeaderActive : hovered ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg), 3.0f);
		const float inset = size * 0.2f;
		const ImVec2 frameMin(min.x + inset, min.y + inset), frameMax(max.x - inset, max.y - inset);
		draw->AddRect(frameMin, frameMax, ImGui::GetColorU32(ImGuiCol_TextDisabled), 0.0f, 1.0f);
		const float extent = (frameMax.x - frameMin.x);
		const float box = extent * 0.32f;
		// Yatay: 0 sol, 1 orta, 2 sağ, 3 esnek. Dikey: 0 üst, 1 orta, 2 alt, 3 esnek.
		const auto span = [&](int index, float from, float to, float& outMin, float& outMax) {
			const float length = to - from;
			if (index == 3) {
				outMin = from + 1.0f;
				outMax = to - 1.0f;
				return;
			}
			const float center = from + length * (static_cast<float>(index) * 0.5f);
			outMin = std::clamp(center - box * 0.5f, from, to - box);
			outMax = outMin + box;
		};
		float x0, x1, y0, y1;
		span(column, frameMin.x, frameMax.x, x0, x1);
		span(row, frameMin.y, frameMax.y, y0, y1);
		draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(240, 150, 50, 255), 1.0f);
		return clicked;
	}

	// currentSize: öğenin şu anki gerçek boyutu (esneyen öğede parent'tan gelen): yapışık yerleşime geçince bu boyutta kalır.
	EditResult drawAnchorPresets(RectTransform& rect, Vector2 currentSize) {
		EditResult result;
		Gui::property("Yerleşim", "Hazır yerleşimler: öğeyi bir kenara / köşeye yapıştırır ya da parent'la birlikte esnetir.");
		const auto indexOf = [](float min, float max) {
			if (min == 0.0f && max == 1.0f)
				return 3;
			if (min != max)
				return -1;
			return min == 0.0f ? 0 : min == 0.5f ? 1 : min == 1.0f ? 2 : -1;
		};
		const int currentColumn = indexOf(rect.anchorMin.x, rect.anchorMax.x), currentRow = indexOf(rect.anchorMin.y, rect.anchorMax.y);
		static const char* columns[] = { "sol", "orta", "sağ", "yatay esnek" };
		static const char* rows[] = { "üst", "orta", "alt", "dikey esnek" };
		const std::string label = currentColumn >= 0 && currentRow >= 0
			? std::format(ICON_FA_CROP_SIMPLE "  {} / {}", rows[currentRow], columns[currentColumn]) : std::string(ICON_FA_CROP_SIMPLE "  özel");
		if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0.0f)))
			ImGui::OpenPopup("##anchorPresets");
		if (ImGui::BeginPopup("##anchorPresets")) {
			ImGui::TextDisabled("Öğe seçilen yere yapışır (konumu sıfırlanır; esneyen eksende parent'ı kaplar).");
			for (int row = 0; row < 4; ++row) {
				for (int column = 0; column < 4; ++column) {
					if (column > 0)
						ImGui::SameLine();
					ImGui::PushID(row * 4 + column);
					if (anchorPresetButton(row, column, row == currentRow && column == currentColumn)) {
						const float values[3] = { 0.0f, 0.5f, 1.0f };
						const Vector2 size = currentSize;
						const auto apply = [&](int index, float& anchorMin, float& anchorMax, float& pivot, float& extent, float own) {
							if (index == 3) {
								anchorMin = 0.0f;
								anchorMax = 1.0f;
								pivot = 0.5f;
								extent = 0.0f;
							}
							else {
								anchorMin = anchorMax = pivot = values[index];
								extent = own > 0.0f ? own : 100.0f;
							}
						};
						apply(column, rect.anchorMin.x, rect.anchorMax.x, rect.pivot.x, rect.size.x, size.x);
						apply(row, rect.anchorMin.y, rect.anchorMax.y, rect.pivot.y, rect.size.y, size.y);
						rect.position = Vector2::zero;
						result.changed = result.activated = result.committed = true;
						ImGui::CloseCurrentPopup();
					}
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
						ImGui::SetTooltip("%s / %s", rows[row], columns[column]);
					ImGui::PopID();
				}
			}
			ImGui::EndPopup();
		}
		return result;
	}
}

void InspectorPanel::onImGuiRender(EditorContext& context) {
	if (!open)
		return;
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	if (const Entity entity = context.getPrimarySelection()) {
		if (context.selection.getEntities().size() > 1)
			Gui::hint(std::format("{} entity seçili; sonuncusu gösteriliyor.", context.selection.getEntities().size()).c_str());
		drawEntity(context, entity);
	}
	else if (context.selection.getAsset().isValid()) {
		drawAsset(context, context.selection.getAsset());
	}
	else {
		ImGui::Spacing();
		Gui::centeredText("Bir entity ya da asset seçin.");
	}
	ImGui::End();
}

void InspectorPanel::drawHeader(EditorContext& context, Entity entity) {
	const bool editing = context.isEditing();
	if (m_headerEntity != entity.getID() || !ImGui::IsAnyItemActive()) {
		m_headerEntity = entity.getID();
		m_nameBuffer = entity.getName();
		m_tagBuffer = entity.getTag();
	}
	const EntityHeader before = EntityHeader::capture(entity);

	bool active = entity.isActive();
	if (ImGui::Checkbox("##active", &active)) {
		EntityHeader after = before;
		after.active = active;
		if (editing)
			context.execute(std::make_unique<EntityHeaderCommand>(active ? "Etkinleştir" : "Devre dışı bırak", entity.getID(), before, after));
		else
			entity.setActive(active);
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Etkin (kapalıyken entity ve çocukları güncellenmez, çizilmez)");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	Gui::inputText("##name", m_nameBuffer);
	if (ImGui::IsItemDeactivatedAfterEdit() && !m_nameBuffer.empty() && m_nameBuffer != before.name) {
		EntityHeader after = before;
		after.name = m_nameBuffer;
		if (editing)
			context.execute(std::make_unique<EntityHeaderCommand>("Yeniden adlandır", entity.getID(), before, after));
		else
			entity.setName(m_nameBuffer);
	}
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled("Etiket");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	Gui::inputText("##tag", m_tagBuffer);
	if (ImGui::IsItemDeactivatedAfterEdit() && m_tagBuffer != before.tag) {
		EntityHeader after = before;
		after.tag = m_tagBuffer;
		if (editing)
			context.execute(std::make_unique<EntityHeaderCommand>("Etiket", entity.getID(), before, after));
		else
			entity.setTag(m_tagBuffer);
	}

	// Katman (fizikte çarpışma matrisi ve sorgular; adlar Proje Ayarları > Katmanlar'da)
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled("Katman");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-FLT_MIN);
	const auto layerLabel = [](int layer) {
		const std::string& name = Layers::getName(layer);
		return std::format("{}: {}", layer, name.empty() ? std::string("(adsız)") : name);
	};
	if (ImGui::BeginCombo("##layer", layerLabel(before.layer).c_str())) {
		for (int layer = 0; layer < LayerMask::Count; ++layer) {
			if (Layers::getName(layer).empty() && layer != before.layer)
				continue;
			if (ImGui::Selectable(layerLabel(layer).c_str(), layer == before.layer) && layer != before.layer) {
				EntityHeader after = before;
				after.layer = layer;
				if (editing)
					context.execute(std::make_unique<EntityHeaderCommand>("Katman", entity.getID(), before, after));
				else
					entity.setLayer(layer);
			}
		}
		ImGui::Separator();
		if (ImGui::Selectable(ICON_FA_LAYER_GROUP "  Katmanları düzenle..."))
			context.projectSettingsTab = "Katmanlar";
		ImGui::EndCombo();
	}

	// Prefab örneği: prefab'ın adı ve işlemleri
	if (PrefabUtility::isPartOfInstance(entity)) {
		const Entity instanceRoot = PrefabUtility::getInstanceRoot(entity);
		const UUID prefab = PrefabUtility::getPrefab(entity);
		const AssetMetadata* metadata = context.assets ? context.assets->getMetadata(prefab) : nullptr;
		std::string prefabName = metadata ? metadata->name : std::string("?");
		if (prefabName.ends_with(".cprefab"))
			prefabName.resize(prefabName.size() - 8);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("Prefab");
		ImGui::SameLine();
		ImGui::TextColored(Gui::PrefabColor, ICON_FA_CUBE "  %s", prefabName.c_str());
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("Örneğin kökü: %s", instanceRoot ? instanceRoot.getName().c_str() : "?");
		ImGui::BeginDisabled(!editing);
		const float openWidth = ImGui::CalcTextSize(ICON_FA_UP_RIGHT_FROM_SQUARE "  Aç").x + ImGui::GetStyle().FramePadding.x * 2.0f;
		ImGui::SameLine();
		const float rightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), rightEdge - openWidth));
		if (ImGui::SmallButton(ICON_FA_UP_RIGHT_FROM_SQUARE "  Aç"))
			context.requestedPrefab = prefab;
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("Prefab'ı düzenle (bütün örnekler güncellenir)");
		ImGui::BeginDisabled(!m_instanceHasOverrides);
		if (ImGui::SmallButton(ICON_FA_UPLOAD "  Uygula"))
			Actions::applyPrefab(context, entity);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Bu örneğin değişikliklerini (mavi işaretliler) prefab'a yazar; bütün örnekler güncellenir.");
		ImGui::SameLine();
		if (ImGui::SmallButton(ICON_FA_ROTATE_LEFT "  Geri dön"))
			Actions::revertPrefab(context, entity);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Bu örneğin değişikliklerini atar (yeri kalır).");
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::SmallButton(ICON_FA_LINK_SLASH))
			Actions::unpackPrefab(context, entity);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Prefab bağlantısını kopar: nesneler sıradan nesne olur.");
		ImGui::EndDisabled();
	}
	ImGui::Separator();
}

void InspectorPanel::drawEntity(EditorContext& context, Entity entity) {
	// Prefab örneği: override edilenler işaretlenir. Fark, seçim, komut geçmişi ya da asset'ler değişince (ve Play'deki
	// doğrudan değişiklikler için yarım saniyede bir) yeniden hesaplanır.
	if (!PrefabUtility::isPartOfInstance(entity)) {
		m_overridden.clear();
		m_instanceHasOverrides = false;
		m_overrideEntity = UUID::invalid();
	}
	else {
		const double now = ImGui::GetTime();
		const uint64_t assetsVersion = context.assets ? context.assets->getGeneration() : 0;
		if (m_overrideEntity != entity.getID() || m_overrideHistory != context.history.getVersion() || m_overrideAssets != assetsVersion
			|| now - m_overrideTime > 0.5) {
			PrefabUtility::OverrideSummary summary = PrefabUtility::summarizeOverrides(entity);
			m_overridden = std::move(summary.properties);
			m_instanceHasOverrides = summary.instanceHasOverrides;
			m_overrideEntity = entity.getID();
			m_overrideHistory = context.history.getVersion();
			m_overrideAssets = assetsVersion;
			m_overrideTime = now;
		}
	}
	drawHeader(context, entity);

	// Yerleşik bileşenler (kayıt defteri sırasıyla), sonra Behaviour'lar (eklenme sırasıyla).
	entt::registry& registry = SceneHost::getRegistry(*entity.getScene());
	const entt::entity handle = SceneHost::getHandle(entity);
	const bool rectInsteadOfTransform = hidesTransform(entity);
	for (const ComponentType& component : ComponentRegistry::getBuiltinTypes()) {
		if (!component.has(registry, handle))
			continue;
		if (rectInsteadOfTransform && component.name == "Transform") {
			drawComponent(context, entity, { "RectTransform" }, componentIcon("RectTransform"), true, 0);
			continue;
		}
		if (rectInsteadOfTransform && component.name == "RectTransform")
			continue;	// Transform'un yerinde çizildi
		drawComponent(context, entity, { std::string(component.name) }, componentIcon(component.name), component.removable, 0);
	}
	const size_t behaviourCount = SceneHost::getBehaviourCount(entity);
	for (size_t i = 0; i < behaviourCount; ++i) {
		const Detail::BehaviourType* type = SceneHost::getBehaviourType(entity, i);
		if (type && SceneHost::getBehaviour(entity, i))
			drawComponent(context, entity, { type->name, true, i }, ICON_FA_CODE, true, behaviourCount);
	}
	// Tanınmayan (ör. derlenmemiş) script ve bileşenler: verisi korunuyor.
	if (const UnresolvedDataComponent* unresolved = registry.try_get<UnresolvedDataComponent>(handle)) {
		for (const auto& [name, yaml] : unresolved->components)
			Gui::hint(std::format(ICON_FA_TRIANGLE_EXCLAMATION "  Bilinmeyen bileşen '{}': verisi korunuyor.", name).c_str());
		for (size_t i = 0; i < unresolved->behaviours.size(); ++i)
			Gui::hint(ICON_FA_TRIANGLE_EXCLAMATION "  Bulunamayan bir script (derlenmemiş ya da adı değişmiş olabilir): verisi korunuyor.");
	}

	ImGui::Spacing();
	drawAddComponent(context, entity);
}

void InspectorPanel::drawComponent(EditorContext& context, Entity entity, const ComponentRef& component, const char* icon, bool removable,
	size_t behaviourCount) {
	const Reflection::TypeInfo* type = nullptr;
	void* object = resolveComponent(entity, component, &type);
	if (!object)
		return;
	const bool editing = context.isEditing();
	const std::string key = componentKey(entity, component);
	ImGui::PushID(key.c_str());

	// Prefab override'larındaki adı: "Light", script'lerde "Tip#aynı tipteki sırası".
	std::string overrideKey = component.type;
	if (component.behaviour) {
		int occurrence = 0;
		for (size_t i = 0; i < component.index; ++i) {
			const Detail::BehaviourType* other = SceneHost::getBehaviourType(entity, i);
			occurrence += other && other->name == component.type ? 1 : 0;
		}
		overrideKey += "#" + std::to_string(occurrence);
	}
	const bool addedToInstance = isOverridden("+" + overrideKey);
	const std::string title = std::string(icon) + "  " + component.type + (addedToInstance ? "  (+)" : "") + "###header";
	const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
	if (addedToInstance)
		ImGui::PushStyleColor(ImGuiCol_Text, Gui::PrefabColor);
	const bool expanded = ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_Framed);
	if (addedToInstance)
		ImGui::PopStyleColor();
	if (addedToInstance && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Bu bileşen prefab'da yok, örneğe eklendi.");

	// Başlığın sağında menü: sıfırla, kaldır, kopyala/yapıştır, sırala.
	ImGui::SameLine(right - ImGui::GetFrameHeight());
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
	if (ImGui::Button(ICON_FA_ELLIPSIS_VERTICAL, ImVec2(ImGui::GetFrameHeight(), 0.0f)))
		ImGui::OpenPopup("##componentMenu");
	ImGui::PopStyleColor();
	if (ImGui::BeginPopup("##componentMenu")) {
		const std::string current = captureComponent(entity, component);
		if (ImGui::MenuItem(ICON_FA_ROTATE_LEFT "  Sıfırla", nullptr, false, editing)) {
			const std::string defaults = defaultComponentData(component);
			if (!defaults.empty())
				context.execute(std::make_unique<ComponentDataCommand>("Sıfırla: " + component.type, entity.getID(), component, current, defaults));
		}
		if (ImGui::MenuItem(ICON_FA_COPY "  Değerleri kopyala")) {
			m_copiedType = component.type;
			m_copiedData = current;
		}
		if (ImGui::MenuItem(ICON_FA_PASTE "  Değerleri yapıştır", nullptr, false, editing && m_copiedType == component.type))
			context.execute(std::make_unique<ComponentDataCommand>("Değerleri yapıştır", entity.getID(), component, current, m_copiedData));
		if (component.behaviour) {
			ImGui::Separator();
			if (ImGui::MenuItem(ICON_FA_ARROW_UP "  Yukarı taşı", nullptr, false, editing && component.index > 0))
				context.execute(std::make_unique<MoveBehaviourCommand>(entity.getID(), component.index, component.index - 1));
			if (ImGui::MenuItem(ICON_FA_ARROW_DOWN "  Aşağı taşı", nullptr, false, editing && component.index + 1 < behaviourCount))
				context.execute(std::make_unique<MoveBehaviourCommand>(entity.getID(), component.index, component.index + 1));
		}
		if (removable) {
			ImGui::Separator();
			if (ImGui::MenuItem(ICON_FA_TRASH "  Bileşeni kaldır", nullptr, false, editing)) {
				m_pending.erase(key);
				context.execute(std::make_unique<RemoveComponentCommand>(entity.getID(), component));
				ImGui::EndPopup();
				ImGui::PopID();
				return;
			}
		}
		ImGui::EndPopup();
	}

	if (expanded) {
		const std::string before = editing ? captureComponent(entity, component) : std::string();
		FieldContext fields{ entity.getScene(), context.assets };
		if (!m_overridden.empty()) {
			fields.overridden = &m_overridden;
			fields.overridePrefix = overrideKey + ".";
		}
		EditResult result;
		if (Gui::beginProperties("##props")) {
			result = drawComponentBody(context, entity, component, object, type, fields);
			Gui::endProperties();
		}
		drawComponentStatus(context, entity, component);
		// Undo: düzenleme başlarken anlık görüntü, bitince komut (bir sürükleme tek adım).
		if (editing) {
			if (result.activated)
				m_pending[key] = before;
			if (result.committed) {
				const auto it = m_pending.find(key);
				const std::string start = it != m_pending.end() ? it->second : before;
				if (it != m_pending.end())
					m_pending.erase(it);
				const std::string after = captureComponent(entity, component);
				if (after != start)
					context.execute(std::make_unique<ComponentDataCommand>(component.type, entity.getID(), component, start, after));
			}
		}
	}
	ImGui::PopID();
}

void InspectorPanel::drawComponentStatus(EditorContext& context, Entity entity, const ComponentRef& component) {
	if (component.type == "Canvas") {
		const Canvas* canvas = entity.getComponent<Canvas>();
		if (!canvas)
			return;
		for (Entity parent = entity.getParent(); parent; parent = parent.getParent()) {
			if (parent.hasComponent<Canvas>()) {
				Gui::hint(ICON_FA_CIRCLE_INFO "  Başka bir canvas'ın altında: onun bir öğesi gibi yerleşir (bu ayarlar kullanılmaz).");
				return;
			}
		}
		if (canvas->renderMode == CanvasRenderMode::ScreenSpace) {
			const glm::vec2 screen = GameInput::getScreenSize();
			const float scale = UISystem::computeCanvasScale(*canvas, screen);
			ImGui::TextDisabled(ICON_FA_DISPLAY "  Oyun görüntüsü %.0f x %.0f  |  ölçek %.2f  |  %.0f x %.0f UI pikseli", screen.x, screen.y, scale,
				screen.x / scale, screen.y / scale);
		}
		else {
			ImGui::TextDisabled(ICON_FA_CUBE "  Dünyada: boyutu RectTransform'da (Size), yeri ve dönüşü Transform'da.");
		}
	}
	else if (component.type == "RectTransform") {
		bool underCanvas = false;
		for (Entity current = entity; current && !underCanvas; current = current.getParent())
			underCanvas = current.hasComponent<Canvas>();
		if (!underCanvas)
			Gui::hint(ICON_FA_TRIANGLE_EXCLAMATION "  Bir Canvas'ın altında değil: arayüz öğesi olarak çizilmez.");
	}
	else if (component.type == "UIButton") {
		if (!entity.hasComponent<UIImage>())
			Gui::hint(ICON_FA_CIRCLE_INFO "  Renkler aynı nesnedeki UIImage'a uygulanır; bu nesnede UIImage yok.");
		if (!context.isEditing()) {
			if (const UIButton* button = entity.getComponent<UIButton>())
				ImGui::TextDisabled("%s", button->isPressed() ? ICON_FA_HAND_POINTER "  Basılı" : button->isHovered() ? ICON_FA_HAND_POINTER "  Üstünde" : "  Bekliyor");
		}
	}
	else if (component.type == "AudioListener") {
		ImGui::TextDisabled("Sesler bu nesnenin konumundan ve yönünden duyulur.");
		size_t listeners = 0;
		for (const Entity other : entity.getScene()->findEntitiesWith<AudioListener>())
			listeners += other.isActiveInHierarchy() ? 1 : 0;
		if (listeners > 1)
			Gui::hint(std::format(ICON_FA_TRIANGLE_EXCLAMATION "  Sahnede {} etkin AudioListener var: yalnızca biri duyar.", listeners).c_str());
	}
	else if (component.type == "SkinnedMeshRenderer") {
		const SkinnedMeshRenderer* renderer = entity.getComponent<SkinnedMeshRenderer>();
		if (!renderer)
			return;
		const std::shared_ptr<const MeshSkin> skin = context.assets && renderer->mesh.getID().isValid() ? context.assets->getMeshSkin(renderer->mesh.getID()) : nullptr;
		size_t missing = 0;
		for (const Entity bone : renderer->bones)
			missing += bone.isValid() ? 0 : 1;
		if (!skin) {
			if (renderer->mesh.getID().isValid() && !(context.assets && context.assets->isLoading(renderer->mesh.getID())))
				Gui::hint(ICON_FA_TRIANGLE_EXCLAMATION "  Mesh skin'li değil: MeshRenderer gibi çizilir.");
			return;
		}
		ImGui::TextDisabled(ICON_FA_BONE "  %zu kemik (mesh %u eklem bekliyor)", renderer->bones.size(), skin->getJointCount());
		if (missing > 0 || renderer->bones.size() < skin->getJointCount())
			Gui::hint(std::format(ICON_FA_TRIANGLE_EXCLAMATION "  {} kemik eksik: o eklemlere bağlı köşeler nesneyle birlikte durur.",
				missing + (skin->getJointCount() > renderer->bones.size() ? skin->getJointCount() - renderer->bones.size() : 0)).c_str());
		if (skin->getJointCount() > SceneRenderer::MaxJoints)
			Gui::hint(std::format(ICON_FA_TRIANGLE_EXCLAMATION "  En çok {} eklem çizilir.", SceneRenderer::MaxJoints).c_str());
	}
	else if (component.type == "Animator") {
		const Animator* animator = entity.getComponent<Animator>();
		if (!animator)
			return;
		if (context.isEditing()) {
			if (animator->clips.empty())
				Gui::hint(ICON_FA_TRIANGLE_EXCLAMATION "  Klip yok: bir modelin animasyonlarını Clips listesine sürükleyin.");
			return;
		}
		if (animator->isPlaying()) {
			const AnimationClip clip = animator->getCurrentClip();
			ImGui::TextDisabled(ICON_FA_PLAY "  %s: %s / %s", clip.getName().c_str(), formatDuration(animator->getTime()).c_str(),
				formatDuration(clip.getLength()).c_str());
		}
		else {
			ImGui::TextDisabled(ICON_FA_STOP "  Durdu");
		}
	}
	else if (component.type == "AudioSource" && !context.isEditing()) {
		// Oyun çalışırken: kaynağın durumu.
		const AudioSource* source = entity.getComponent<AudioSource>();
		if (!source)
			return;
		if (source->isPlaying())
			ImGui::TextDisabled(ICON_FA_PLAY "  Çalıyor: %s / %s", formatDuration(source->getTime()).c_str(), formatDuration(source->clip.getLength()).c_str());
		else
			ImGui::TextDisabled(ICON_FA_STOP "  Çalmıyor");
	}
}

EditResult InspectorPanel::drawComponentBody(EditorContext& context, Entity entity, const ComponentRef& component, void* object,
	const Reflection::TypeInfo* type, const FieldContext& fields) {
	EditResult result;
	if (component.type == "BoxCollider" || component.type == "SphereCollider" || component.type == "CapsuleCollider") {
		// Sahnede tutamaçlarla boyutlandırma (Unity: Edit Collider)
		const bool active = context.colliderEdit == component.type && context.colliderEditEntity == entity.getID();
		Gui::property("Düzenle", "Sahne görünümünde yüzlerdeki tutamaçlarla boyutlandır (Escape: bitir).");
		if (Gui::toggleButton(ICON_FA_PEN_RULER "  Collider'ı düzenle", active)) {
			context.colliderEdit = active ? std::string() : component.type;
			context.colliderEditEntity = active ? UUID::invalid() : entity.getID();
		}
	}
	if (component.behaviour) {
		auto* behaviour = static_cast<Behaviour*>(object);
		bool enabled = behaviour->isEnabled();
		Gui::property("Etkin", "Kapalıyken onUpdate çağrılmaz.", fields.isOverridden("enabled"));
		const bool changed = ImGui::Checkbox("##enabled", &enabled);
		result.track(changed);
		if (changed)
			behaviour->setEnabled(enabled);
		if (type)
			result |= drawFields(*type, object, fields);
		else
			ImGui::TextDisabled("(kaydedilen alanı yok)");
		return result;
	}
	if (component.type == "Transform")
		return drawTransform(entity, *static_cast<Transform*>(object));
	if (!type)
		return result;
	if (component.type == "RectTransform") {
		auto& rect = *static_cast<RectTransform*>(object);
		// Kök canvas: ekranda yeri ve boyutu oyun görüntüsünden gelir; dünyada yalnızca boyutu ve dayanak noktası kullanılır
		// (yeri ve dönüşü Transform'da).
		bool nested = false;
		for (Entity parent = entity.getParent(); parent && !nested; parent = parent.getParent())
			nested = parent.hasComponent<Canvas>();
		if (const Canvas* canvas = entity.getComponent<Canvas>(); canvas && !nested) {
			if (canvas->renderMode == CanvasRenderMode::ScreenSpace) {
				Gui::hint(ICON_FA_DISPLAY "  Ekran canvas'ı: oyun görüntüsünü kaplar; yeri ve boyutu ekrandan gelir.");
				return result;
			}
			result |= drawNamedField(*type, object, "size", fields);
			result |= drawNamedField(*type, object, "pivot", fields);
			return result;
		}
		UILayout layout;
		UISystem::computeLayout(*entity.getScene(), GameInput::getScreenSize(), layout);
		const UIElementLayout* element = layout.find(entity);
		result |= drawAnchorPresets(rect, element ? fromGlm(element->size) : rect.size);
		result |= drawFields(*type, object, fields);
		return result;
	}
	if (component.type == "Canvas") {
		const auto& canvas = *static_cast<const Canvas*>(object);
		result |= drawNamedField(*type, object, "renderMode", fields);
		if (canvas.renderMode == CanvasRenderMode::ScreenSpace) {
			result |= drawNamedField(*type, object, "scaleMode", fields);
			if (canvas.scaleMode == CanvasScaleMode::ScaleWithScreenSize) {
				result |= drawNamedField(*type, object, "referenceResolution", fields);
				result |= drawNamedField(*type, object, "matchWidthOrHeight", fields);
			}
			else {
				result |= drawNamedField(*type, object, "scaleFactor", fields);
			}
			result |= drawNamedField(*type, object, "sortOrder", fields);
		}
		else {
			result |= drawNamedField(*type, object, "pixelsPerUnit", fields);
		}
		return result;
	}
	if (component.type == "Light") {
		// Yalnızca ışığın türüne uyan alanlar.
		const auto& light = *static_cast<const Light*>(object);
		result |= drawNamedField(*type, object, "type", fields);
		result |= drawNamedField(*type, object, "color", fields);
		result |= drawNamedField(*type, object, "intensity", fields);
		if (light.type != LightType::Directional)
			result |= drawNamedField(*type, object, "range", fields);
		if (light.type == LightType::Spot)
			result |= drawNamedField(*type, object, "spotAngle", fields);
		result |= drawNamedField(*type, object, "shadows", fields);
		if (light.shadows) {
			result |= drawNamedField(*type, object, "shadowResolution", fields);
			result |= drawNamedField(*type, object, "shadowStrength", fields);
			if (light.type == LightType::Directional)
				result |= drawNamedField(*type, object, "shadowDistance", fields);
			result |= drawNamedField(*type, object, "shadowBias", fields);
			result |= drawNamedField(*type, object, "shadowNormalBias", fields);
		}
		return result;
	}
	if (component.type == "Camera") {
		const auto& camera = *static_cast<const Camera*>(object);
		result |= drawNamedField(*type, object, "projection", fields);
		result |= drawNamedField(*type, object, camera.projection == ProjectionType::Perspective ? "fieldOfView" : "orthographicSize", fields);
		result |= drawNamedField(*type, object, "nearClip", fields);
		result |= drawNamedField(*type, object, "farClip", fields);
		result |= drawNamedField(*type, object, "primary", fields);
		result |= drawNamedField(*type, object, "backgroundColor", fields);
		return result;
	}
	return drawFields(*type, object, fields);
}

EditResult InspectorPanel::drawTransform(Entity entity, Transform& transform) {
	EditResult result;
	Gui::property("Position", "Konum (parent'a göre)", isOverridden("Transform.position"));
	result |= drawVector3("##position", transform.position);

	// Euler açıları: dönüş dışarıdan değiştiyse (undo, gizmo, script) ondan yeniden hesaplanır; yoksa kullanıcının
	// yazdığı değer korunur (ör. 200° yazınca -160°'ye dönmez).
	EulerHint& hint = m_eulerHints[entity.getID()];
	if (!hint.valid || hint.rotation != transform.rotation) {
		hint.euler = transform.rotation.getEulerAngles();
		// Kayan nokta artığı: "-0.000" yerine 0.
		for (float* angle : { &hint.euler.x, &hint.euler.y, &hint.euler.z }) {
			if (std::abs(*angle) < 1.0e-3f)
				*angle = 0.0f;
		}
		hint.rotation = transform.rotation;
		hint.valid = true;
	}
	Gui::property("Rotation", "Dönüş, Euler açıları (derece)", isOverridden("Transform.rotation"));
	const EditResult rotation = drawVector3("##rotation", hint.euler, 0.5f);
	if (rotation.changed) {
		transform.rotation = Quaternion::euler(hint.euler);
		hint.rotation = transform.rotation;
	}
	result |= rotation;

	Gui::property("Scale", "Ölçek", isOverridden("Transform.scale"));
	result |= drawVector3("##scale", transform.scale, 0.02f, 1.0f);
	return result;
}

void InspectorPanel::drawAddComponent(EditorContext& context, Entity entity) {
	const float width = std::min(260.0f, ImGui::GetContentRegionAvail().x);
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * 0.5f);
	ImGui::BeginDisabled(!context.isEditing());
	if (ImGui::Button(ICON_FA_PLUS "  Bileşen ekle", ImVec2(width, 0.0f))) {
		m_addFilter.clear();
		ImGui::OpenPopup("##addComponent");
	}
	ImGui::EndDisabled();
	if (!ImGui::BeginPopup("##addComponent"))
		return;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(width);
	Gui::inputText("##filter", m_addFilter);
	const std::string filter = toLower(m_addFilter);
	const auto matches = [&](std::string_view name) { return filter.empty() || toLower(std::string(name)).find(filter) != std::string::npos; };

	entt::registry& registry = SceneHost::getRegistry(*entity.getScene());
	const entt::entity handle = SceneHost::getHandle(entity);
	// Yerleşik bileşenler kategorilerine göre (Render, Fizik...): kategoriler ilk görüldükleri sırayla, her biri tek başlık
	// altında (sonradan kaydedilen bir bileşen kendi kategorisine katılır); boş kategori başlığı çıkmaz.
	const auto& builtins = ComponentRegistry::getBuiltinTypes();
	std::vector<std::string_view> categories;
	for (const ComponentType& component : builtins)
		if (std::find(categories.begin(), categories.end(), component.category) == categories.end())
			categories.push_back(component.category);
	for (const std::string_view category : categories) {
		bool header = false;
		for (const ComponentType& component : builtins) {
			if (component.category != category || !component.removable || component.has(registry, handle) || !matches(component.name))
				continue;
			if (!header) {
				ImGui::SeparatorText(std::string(category).c_str());
				header = true;
			}
			const std::string label = std::string(componentIcon(component.name)) + "  " + std::string(component.name);
			if (ImGui::Selectable(label.c_str())) {
				context.execute(std::make_unique<AddComponentCommand>(entity.getID(), std::string(component.name), false));
				ImGui::CloseCurrentPopup();
			}
		}
	}
	ImGui::SeparatorText("Script'ler");
	bool anyScript = false;
	for (const Detail::BehaviourType* type : ComponentRegistry::getBehaviourTypes()) {
		if (!matches(type->name))
			continue;
		anyScript = true;
		const std::string label = std::string(ICON_FA_CODE "  ") + type->name;
		if (ImGui::Selectable(label.c_str())) {
			context.execute(std::make_unique<AddComponentCommand>(entity.getID(), type->name, true));
			ImGui::CloseCurrentPopup();
		}
	}
	if (!anyScript)
		ImGui::TextDisabled("(script yok)");
	ImGui::EndPopup();
}

void InspectorPanel::drawAsset(EditorContext& context, UUID id) {
	AssetManager* assets = context.assets;
	const AssetMetadata* metadata = assets ? assets->getMetadata(id) : nullptr;
	if (!metadata) {
		Gui::centeredText("Asset bulunamadı.");
		return;
	}
	ImGui::Text("%s  %s", assetIcon(metadata->type), metadata->name.c_str());
	if (!metadata->path.empty())
		ImGui::TextDisabled("%s", metadata->path.c_str());
	ImGui::TextDisabled("%s  |  %016llX", assetTypeName(metadata->type), static_cast<unsigned long long>(metadata->id.getValue()));
	ImGui::Separator();

	auto* editorAssets = dynamic_cast<EditorAssetManager*>(assets);
	switch (metadata->type) {
	case AssetType::Texture: {
		if (const TextureAsset* texture = assets->getTexture(id); texture && texture->width > 0) {
			const float width = std::min(ImGui::GetContentRegionAvail().x, 256.0f);
			const float height = width * static_cast<float>(texture->height) / static_cast<float>(texture->width);
			ImGui::Image(Catalyst::UI::textureRef(texture->texture), ImVec2(width, height));
			ImGui::TextDisabled("%u x %u", texture->width, texture->height);
		}
		// Import ayarları .meta'ya yazılır; dosya izleyicisi texture'ı yeniden yükler.
		if (editorAssets && metadata->hasFile()) {
			ImGui::SeparatorText("Import ayarları");
			AssetMetadata* mutableMetadata = editorAssets->getRegistry().getMutable(id);
			bool changed = false;
			if (Gui::beginProperties("##import")) {
				Gui::property("sRGB", "Renk texture'ı (albedo, emissive). Normal map, maske ve veri texture'larında kapatın.");
				changed |= ImGui::Checkbox("##srgb", &mutableMetadata->texture.sRGB);
				Gui::property("Mip map'ler", "Uzaktan bakınca titremeyi önler.");
				changed |= ImGui::Checkbox("##mips", &mutableMetadata->texture.generateMips);
				Gui::endProperties();
			}
			if (changed)
				editorAssets->getRegistry().writeMeta(*mutableMetadata);
		}
		break;
	}
	case AssetType::Material:
		// Küre önizlemesi: değişiklikler hemen görünür (önizleme materyal değişince yeniden çizilir).
		if (context.thumbnails) {
			const float size = std::min(ImGui::GetContentRegionAvail().x, static_cast<float>(ThumbnailRenderer::Size));
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - size) * 0.5f);
			if (const RHI::TextureHandle preview = context.thumbnails->get(context, id); preview.isValid())
				ImGui::Image(Catalyst::UI::textureRef(preview), ImVec2(size, size));
			else
				ImGui::Dummy(ImVec2(size, size));
		}
		drawMaterialInspector(id, FieldContext{ context.editScene.get(), assets });
		break;
	case AssetType::Model: {
		if (const ModelAsset* model = assets->getModel(id)) {
			ImGui::Text("%zu mesh, %zu materyal, %zu nesne", model->meshes.size(), model->materials.size(), model->nodes.size());
			if (!model->skins.empty() || !model->animations.empty())
				ImGui::Text("%zu skin, %zu animasyon", model->skins.size(), model->animations.size());
			ImGui::BeginDisabled(!context.isEditing());
			if (ImGui::Button(ICON_FA_PLUS "  Sahneye ekle")) {
				if (const Entity root = instantiateModel(*assets, *context.editScene, id))
					context.execute(EntityPresenceCommand::created("Model ekle: " + metadata->name, { root }));
			}
			ImGui::EndDisabled();
		}
		else {
			ImGui::TextDisabled("Yükleniyor...");
		}
		break;
	}
	case AssetType::Scene:
		if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Sahneyi aç"))
			context.requestedScene = id;
		break;
	case AssetType::Font: {
		const FontAsset* font = assets->getFont(id);
		if (!font || !font->data) {
			ImGui::TextDisabled(assets->isLoading(id) ? "Hazırlanıyor (ilk kullanımda harf atlası üretilir)..." : "Yazı tipi okunamadı (ayrıntı Konsol'da).");
			break;
		}
		const FontData& data = *font->data;
		ImGui::Text("%zu harf  |  atlas %u x %u", data.glyphs.size(), data.atlasWidth, data.atlasHeight);
		ImGui::TextWrapped("Bir UIText'in Font alanına sürükleyin; script'ten Font::load(\"%s\").", metadata->path.c_str());
		Gui::hint("Türkçe dahil Latin harfleri, noktalama, para birimleri (€, ₺) ve oklar atlasa konur; olmayan harfler '?' çizilir.");
		// Değişken yazı tipi: kalınlık import ayarıdır (.meta'ya yazılır; dosya izleyicisi atlası yeniden üretir).
		if (editorAssets && metadata->hasFile() && data.weightMax > data.weightMin) {
			ImGui::SeparatorText("Import ayarları");
			AssetMetadata* mutableMetadata = editorAssets->getRegistry().getMutable(id);
			if (mutableMetadata && Gui::beginProperties("##fontImport")) {
				Gui::property("Kalınlık", "Değişken yazı tipinin kalınlığı. Aynı dosyanın iki kalınlığı için dosyayı kopyalayın\n"
					"(ör. Baslik.ttf kalın, gövde yazıları hazır yazı tipiyle).");
				struct WeightName { float value; const char* name; };
				static constexpr WeightName names[] = { { 100.0f, "İnce" }, { 200.0f, "Çok hafif" }, { 300.0f, "Hafif" }, { 400.0f, "Normal" },
					{ 500.0f, "Orta" }, { 600.0f, "Yarı kalın" }, { 700.0f, "Kalın" }, { 800.0f, "Çok kalın" }, { 900.0f, "Siyah" } };
				const float current = mutableMetadata->font.weight;
				std::string preview = std::format("Varsayılan ({:.0f})", data.weightDefault);
				for (const WeightName& entry : names)
					if (current == entry.value)
						preview = std::format("{} ({:.0f})", entry.name, entry.value);
				if (current > 0.0f && preview.starts_with("Varsayılan"))
					preview = std::format("{:.0f}", current);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::BeginCombo("##weight", preview.c_str())) {
					std::optional<float> chosen;
					if (ImGui::Selectable(std::format("Varsayılan ({:.0f})", data.weightDefault).c_str(), current <= 0.0f))
						chosen = 0.0f;
					for (const WeightName& entry : names) {
						if (entry.value < data.weightMin || entry.value > data.weightMax)
							continue;
						if (ImGui::Selectable(std::format("{} ({:.0f})", entry.name, entry.value).c_str(), current == entry.value))
							chosen = entry.value;
					}
					ImGui::EndCombo();
					if (chosen && *chosen != current) {
						mutableMetadata->font.weight = *chosen;
						editorAssets->getRegistry().writeMeta(*mutableMetadata);
					}
				}
				Gui::endProperties();
			}
		}
		break;
	}
	case AssetType::AnimationClip: {
		const std::shared_ptr<const AnimationClipData> clip = assets->getAnimationClip(id);
		if (!clip) {
			ImGui::TextDisabled(assets->isLoading(id) ? "Yükleniyor..." : "Animasyon okunamadı (ayrıntı Konsol'da).");
			break;
		}
		ImGui::Text("%s  |  %zu kanal", formatDuration(clip->length).c_str(), clip->channels.size());
		ImGui::TextWrapped("Modelin içinden gelir. Bir Animator'ın Clips listesine sürükleyin; script'ten animator->play(\"%s\").", clip->name.c_str());
		if (ImGui::TreeNodeEx("##targets", ImGuiTreeNodeFlags_SpanAvailWidth, "Hedef nesneler")) {
			std::vector<std::string> paths;
			for (const AnimationChannel& channel : clip->channels) {
				if (std::find(paths.begin(), paths.end(), channel.path) == paths.end())
					paths.push_back(channel.path);
			}
			for (const std::string& path : paths)
				ImGui::BulletText("%s", path.empty() ? "(Animator'ın nesnesi)" : path.c_str());
			ImGui::TreePop();
		}
		break;
	}
	case AssetType::AudioClip: {
		const std::shared_ptr<const AudioClipData> clip = assets->getAudioClip(id);
		if (clip) {
			const bool previewing = AudioEngine::getPreviewClip() == clip.get() && AudioEngine::isPreviewPlaying();
			drawWaveform(*clip, previewing ? AudioEngine::getPreviewTime() : -1.0f);
			if (ImGui::Button(previewing ? ICON_FA_STOP "  Durdur" : ICON_FA_PLAY "  Dinle", ImVec2(110.0f, 0.0f))) {
				if (previewing)
					AudioEngine::stopPreview();
				else
					AudioEngine::playPreview(clip);
			}
			if (!AudioEngine::hasDevice() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
				ImGui::SetTooltip("Ses kartı açılamadı: ses duyulmaz.");
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(formatDuration(clip->getLength()).c_str());
			const std::string channels = clip->channels == 1 ? "mono" : clip->channels == 2 ? "stereo" : std::format("{} kanal", clip->channels);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextDisabled("%u Hz, %s  |  bellekte %s%s", clip->sampleRate, channels.c_str(), formatBytes(clip->getMemorySize()).c_str(),
				clip->compressed ? " (sıkıştırılmış)" : "");
			ImGui::PopTextWrapPos();
		}
		else {
			ImGui::TextDisabled(assets->isLoading(id) ? "Yükleniyor..." : "Ses dosyası okunamadı (ayrıntı Konsol'da).");
		}
		// Import ayarı .meta'ya yazılır; dosya izleyicisi sesi yeniden yükler.
		if (editorAssets && metadata->hasFile()) {
			ImGui::SeparatorText("Import ayarları");
			AssetMetadata* mutableMetadata = editorAssets->getRegistry().getMutable(id);
			if (Gui::beginProperties("##import")) {
				Gui::property("Bellekte", "Otomatik: 10 saniyeye kadar olan sesler açılmış, uzunlar sıkıştırılmış tutulur.\n"
					"Açılmış: çalması en ucuz, bellekte büyük (kısa efektler).\nSıkıştırılmış: bellekte küçük, çalarken açılır (müzik).");
				static const char* loadTypes[] = { "Otomatik", "Açılmış", "Sıkıştırılmış" };
				int loadType = static_cast<int>(mutableMetadata->audio.loadType);
				if (ImGui::Combo("##loadType", &loadType, loadTypes, IM_ARRAYSIZE(loadTypes))) {
					mutableMetadata->audio.loadType = static_cast<AudioLoadType>(loadType);
					editorAssets->getRegistry().writeMeta(*mutableMetadata);
				}
				Gui::endProperties();
			}
		}
		break;
	}
	case AssetType::Prefab: {
		ImGui::BeginDisabled(!context.isEditing());
		if (ImGui::Button(ICON_FA_UP_RIGHT_FROM_SQUARE "  Prefab'ı aç"))
			context.requestedPrefab = id;
		ImGui::SameLine();
		if (ImGui::Button(ICON_FA_PLUS "  Sahneye ekle"))
			Actions::instantiatePrefab(context, id);
		ImGui::EndDisabled();
		if (context.editScene) {
			const size_t count = PrefabUtility::getInstanceRoots(*context.editScene, id).size();
			ImGui::TextDisabled("Açık sahnede %zu örneği var.", count);
		}
		break;
	}
	default:
		break;
	}
}
