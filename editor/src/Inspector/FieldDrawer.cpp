#include "Inspector/FieldDrawer.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;
using Reflection::FieldInfo;
using Reflection::FieldKind;

void EditResult::track(bool changedNow) {
	changed |= changedNow;
	if (ImGui::IsItemActivated())
		activated = true;
	// Sürüklemeler bırakılınca, tek tıklık değişiklikler (onay kutusu, liste) hemen tamamlanır.
	if (ImGui::IsItemDeactivatedAfterEdit() || (changedNow && !ImGui::IsItemActive()))
		committed = true;
}

namespace {
	// "spotAngle" -> "Spot Angle", "move_speed" -> "Move Speed" (Unity'deki gibi okunaklı ad).
	std::string niceName(const std::string& name) {
		std::string result;
		for (size_t i = 0; i < name.size(); ++i) {
			const char c = name[i];
			if (c == '_') {
				if (!result.empty() && result.back() != ' ')
					result += ' ';
				continue;
			}
			const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
			if (upper && i > 0 && !std::isupper(static_cast<unsigned char>(name[i - 1])) && name[i - 1] != '_')
				result += ' ';
			result += result.empty() || result.back() == ' ' ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
		}
		return result;
	}

	int64_t readInteger(const void* value, size_t size) {
		switch (size) {
		case 1: return *static_cast<const int8_t*>(value);
		case 2: return *static_cast<const int16_t*>(value);
		case 4: return *static_cast<const int32_t*>(value);
		default: return *static_cast<const int64_t*>(value);
		}
	}

	void writeInteger(void* value, size_t size, int64_t number) {
		switch (size) {
		case 1: *static_cast<int8_t*>(value) = static_cast<int8_t>(number); break;
		case 2: *static_cast<int16_t*>(value) = static_cast<int16_t>(number); break;
		case 4: *static_cast<int32_t*>(value) = static_cast<int32_t>(number); break;
		default: *static_cast<int64_t*>(value) = number; break;
		}
	}

	AssetType assetTypeOf(FieldKind kind) {
		switch (kind) {
		case FieldKind::Texture: return AssetType::Texture;
		case FieldKind::Mesh: return AssetType::Mesh;
		case FieldKind::Material: return AssetType::Material;
		case FieldKind::Prefab: return AssetType::Prefab;
		case FieldKind::AudioClip: return AssetType::AudioClip;
		case FieldKind::AnimationClip: return AssetType::AnimationClip;
		case FieldKind::Font: return AssetType::Font;
		default: return AssetType::None;
		}
	}

	EditResult drawValue(FieldKind kind, void* value, size_t size, const std::string& enumName, const Reflection::FieldAttributes& attributes,
		const FieldContext& context) {
		EditResult result;
		const bool ranged = attributes.hasRange && attributes.rangeMax > attributes.rangeMin;
		switch (kind) {
		case FieldKind::Bool:
			result.track(ImGui::Checkbox("##v", static_cast<bool*>(value)));
			break;
		case FieldKind::Int: {
			auto* number = static_cast<int32_t*>(value);
			if (ranged)
				result.track(ImGui::SliderInt("##v", number, static_cast<int>(attributes.rangeMin), static_cast<int>(attributes.rangeMax), "%d",
					ImGuiSliderFlags_AlwaysClamp));
			else if (attributes.hasMinimum)
				result.track(ImGui::DragInt("##v", number, 0.1f, static_cast<int>(std::ceil(attributes.minimum)), INT_MAX, "%d", ImGuiSliderFlags_AlwaysClamp));
			else
				result.track(ImGui::DragInt("##v", number, 0.1f));
			break;
		}
		case FieldKind::UInt:
			result.track(ImGui::DragScalar("##v", ImGuiDataType_U32, value, 0.1f));
			break;
		case FieldKind::Int64:
			result.track(ImGui::DragScalar("##v", ImGuiDataType_S64, value, 0.1f));
			break;
		case FieldKind::UInt64:
			result.track(ImGui::DragScalar("##v", ImGuiDataType_U64, value, 0.1f));
			break;
		case FieldKind::Float: {
			auto* number = static_cast<float*>(value);
			if (ranged)
				result.track(ImGui::SliderFloat("##v", number, attributes.rangeMin, attributes.rangeMax, "%.3f", ImGuiSliderFlags_AlwaysClamp));
			else if (attributes.hasMinimum)
				result.track(ImGui::DragFloat("##v", number, 0.05f, attributes.minimum, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp));
			else
				result.track(ImGui::DragFloat("##v", number, 0.05f, 0.0f, 0.0f, "%.3f"));
			break;
		}
		case FieldKind::Double:
			result.track(ImGui::DragScalar("##v", ImGuiDataType_Double, value, 0.05f, nullptr, nullptr, "%.4f"));
			break;
		case FieldKind::String:
			if (attributes.multiline)
				result.track(Gui::inputTextMultiline("##v", *static_cast<std::string*>(value), ImGui::GetTextLineHeight() * 4.0f));
			else
				result.track(Gui::inputText("##v", *static_cast<std::string*>(value)));
			break;
		case FieldKind::Vector2:
			result.track(ImGui::DragFloat2("##v", &static_cast<Vector2*>(value)->x, 0.05f, 0.0f, 0.0f, "%.3f"));
			break;
		case FieldKind::Vector3:
			result |= drawVector3("##v", *static_cast<Vector3*>(value));
			break;
		case FieldKind::Vector4:
			result.track(ImGui::DragFloat4("##v", &static_cast<Vector4*>(value)->x, 0.05f, 0.0f, 0.0f, "%.3f"));
			break;
		case FieldKind::Quaternion: {
			auto* rotation = static_cast<Quaternion*>(value);
			Vector3 euler = rotation->getEulerAngles();
			const bool changed = ImGui::DragFloat3("##v", &euler.x, 0.5f, 0.0f, 0.0f, "%.1f°");
			result.track(changed);
			if (changed)
				*rotation = Quaternion::euler(euler);
			break;
		}
		case FieldKind::Color:
			result.track(ImGui::ColorEdit4("##v", &static_cast<Color*>(value)->r, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaPreviewHalf));
			break;
		case FieldKind::Curve:
			result |= drawCurveField("##v", *static_cast<AnimationCurve*>(value));
			break;
		case FieldKind::UUID:
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%016llX", static_cast<unsigned long long>(static_cast<const UUID*>(value)->getValue()));
			break;
		case FieldKind::Enum: {
			const Reflection::EnumInfo* info = Reflection::findEnum(enumName);
			const int64_t current = readInteger(value, size);
			const Reflection::EnumValue* currentValue = info ? info->find(current) : nullptr;
			const std::string preview = currentValue ? currentValue->name : std::to_string(current);
			if (ImGui::BeginCombo("##v", preview.c_str())) {
				if (info) {
					for (const Reflection::EnumValue& option : info->values) {
						if (ImGui::Selectable(option.name.c_str(), option.value == current) && option.value != current) {
							writeInteger(value, size, option.value);
							result.changed = result.committed = true;
						}
					}
				}
				ImGui::EndCombo();
			}
			break;
		}
		case FieldKind::Entity:
			result |= drawEntityField("##v", *static_cast<Entity*>(value), context);
			break;
		case FieldKind::Texture: {
			auto* texture = static_cast<Texture*>(value);
			UUID id = texture->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::Texture, context);
			if (edit.changed)
				*texture = Texture(id);
			result |= edit;
			break;
		}
		case FieldKind::Mesh: {
			auto* mesh = static_cast<Mesh*>(value);
			UUID id = mesh->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::Mesh, context);
			if (edit.changed)
				*mesh = Mesh(id);
			result |= edit;
			break;
		}
		case FieldKind::Material: {
			auto* material = static_cast<Material*>(value);
			UUID id = material->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::Material, context);
			if (edit.changed)
				*material = Material(id);
			result |= edit;
			break;
		}
		case FieldKind::Prefab: {
			auto* prefab = static_cast<Prefab*>(value);
			UUID id = prefab->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::Prefab, context);
			if (edit.changed)
				*prefab = Prefab(id);
			result |= edit;
			break;
		}
		case FieldKind::AudioClip: {
			auto* clip = static_cast<AudioClip*>(value);
			UUID id = clip->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::AudioClip, context);
			if (edit.changed)
				*clip = AudioClip(id);
			result |= edit;
			break;
		}
		case FieldKind::AnimationClip: {
			auto* clip = static_cast<AnimationClip*>(value);
			UUID id = clip->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::AnimationClip, context);
			if (edit.changed)
				*clip = AnimationClip(id);
			result |= edit;
			break;
		}
		case FieldKind::Font: {
			auto* font = static_cast<Font*>(value);
			UUID id = font->getID();
			const EditResult edit = drawAssetField("##v", id, AssetType::Font, context);
			if (edit.changed)
				*font = Font(id);
			result |= edit;
			break;
		}
		case FieldKind::Array:
			break;	// drawField'da
		}
		return result;
	}

	std::string assetName(UUID id, const FieldContext& context) {
		if (!id.isValid())
			return "(yok)";
		if (const AssetMetadata* metadata = context.assets ? context.assets->getMetadata(id) : nullptr)
			return metadata->name.empty() ? metadata->path : metadata->name;
		return std::format("(bulunamadı: {:016X})", id.getValue());
	}

	const char* assetIcon(AssetType type) {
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
}

EditResult Catalyst::Editor::drawVector3(const char* id, Vector3& value, float speed, float resetValue) {
	EditResult result;
	ImGui::PushID(id);
	// X/Y/Z renkli etiketler (Unity/Unreal'deki gibi); etikete tıklamak değeri sıfırlar.
	const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
	const float labelWidth = ImGui::GetFrameHeight() * 0.75f;
	const float fieldWidth = std::max(20.0f, (ImGui::GetContentRegionAvail().x - 3.0f * (labelWidth + spacing)) / 3.0f);
	static const ImVec4 colors[3] = { { 0.70f, 0.22f, 0.22f, 1.0f }, { 0.30f, 0.60f, 0.20f, 1.0f }, { 0.22f, 0.40f, 0.75f, 1.0f } };
	static const char* labels[3] = { "X", "Y", "Z" };
	float* components[3] = { &value.x, &value.y, &value.z };
	for (int i = 0; i < 3; ++i) {
		if (i > 0)
			ImGui::SameLine(0.0f, spacing);
		ImGui::PushID(i);
		ImGui::PushStyleColor(ImGuiCol_Button, colors[i]);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(colors[i].x + 0.1f, colors[i].y + 0.1f, colors[i].z + 0.1f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, colors[i]);
		const bool reset = ImGui::Button(labels[i], ImVec2(labelWidth, ImGui::GetFrameHeight()));
		ImGui::PopStyleColor(3);
		if (reset && *components[i] != resetValue) {
			*components[i] = resetValue;
			result.changed = result.committed = true;
		}
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetNextItemWidth(fieldWidth + spacing);
		result.track(ImGui::DragFloat("##c", components[i], speed, 0.0f, 0.0f, "%.3f"));
		ImGui::PopID();
	}
	ImGui::PopID();
	return result;
}

EditResult Catalyst::Editor::drawEntityField(const char* id, Entity& value, const FieldContext& context) {
	EditResult result;
	ImGui::PushID(id);
	const std::string label = value ? std::string(ICON_FA_CUBE " ") + value.getName() : std::string("(yok)");
	ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0.0f));
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Hierarchy'den bir entity sürükleyin. Sağ tık: temizle.");
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::EntityPayload); payload && payload->DataSize >= static_cast<int>(sizeof(uint64_t))) {
			uint64_t raw = 0;
			std::memcpy(&raw, payload->Data, sizeof(raw));
			if (context.scene) {
				if (const Entity entity = context.scene->findByID(UUID(raw)); entity && entity != value) {
					value = entity;
					result.changed = result.committed = true;
				}
			}
		}
		ImGui::EndDragDropTarget();
	}
	if (ImGui::BeginPopupContextItem("##clear")) {
		if (ImGui::MenuItem("Temizle", nullptr, false, value.isValid())) {
			value = Entity();
			result.changed = result.committed = true;
		}
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return result;
}

EditResult Catalyst::Editor::drawAssetField(const char* id, UUID& value, AssetType type, const FieldContext& context) {
	EditResult result;
	ImGui::PushID(id);
	const std::string label = std::string(assetIcon(type)) + " " + assetName(value, context);
	if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0.0f)))
		ImGui::OpenPopup("##pick");
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Tıklayın ya da Project panelinden bir %s sürükleyin.", assetTypeName(type));
	if (ImGui::BeginDragDropTarget()) {
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::AssetPayload); payload && payload->DataSize >= static_cast<int>(sizeof(uint64_t))) {
			uint64_t raw = 0;
			std::memcpy(&raw, payload->Data, sizeof(raw));
			// Yalnızca doğru türdeki asset kabul edilir (yanlış tür bırakılırsa bir şey olmaz).
			const AssetMetadata* metadata = context.assets ? context.assets->getMetadata(UUID(raw)) : nullptr;
			if (metadata && metadata->type == type) {
				value = metadata->id;
				result.changed = result.committed = true;
			}
		}
		ImGui::EndDragDropTarget();
	}
	// Seçici: bu türdeki asset'ler, aranabilir.
	if (ImGui::BeginPopup("##pick")) {
		static std::string filter;
		if (ImGui::IsWindowAppearing()) {
			filter.clear();
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::SetNextItemWidth(260.0f);
		Gui::inputText(ICON_FA_MAGNIFYING_GLASS "##filter", filter);
		ImGui::Separator();
		if (ImGui::Selectable("(yok)", !value.isValid())) {
			value = UUID::invalid();
			result.changed = result.committed = true;
		}
		if (context.assets) {
			std::vector<const AssetMetadata*> assets = context.assets->getAssets();
			std::sort(assets.begin(), assets.end(), [](const AssetMetadata* a, const AssetMetadata* b) { return a->name < b->name; });
			ImGui::BeginChild("##list", ImVec2(320.0f, 280.0f));
			for (const AssetMetadata* metadata : assets) {
				if (metadata->type != type || metadata->missing)
					continue;
				const std::string name = metadata->name.empty() ? metadata->path : metadata->name;
				if (!filter.empty()) {
					std::string lowerName = name, lowerFilter = filter;
					std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					std::transform(lowerFilter.begin(), lowerFilter.end(), lowerFilter.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					if (lowerName.find(lowerFilter) == std::string::npos)
						continue;
				}
				ImGui::PushID(static_cast<int>(metadata->id.getValue() & 0x7FFFFFFF));
				const std::string item = std::string(assetIcon(type)) + " " + name + (metadata->builtin ? "  (hazır)" : "");
				if (ImGui::Selectable(item.c_str(), metadata->id == value)) {
					value = metadata->id;
					result.changed = result.committed = true;
					ImGui::CloseCurrentPopup();
				}
				if (!metadata->path.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					ImGui::SetTooltip("%s", metadata->path.c_str());
				ImGui::PopID();
			}
			ImGui::EndChild();
		}
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return result;
}

EditResult Catalyst::Editor::drawField(const FieldInfo& field, void* object, const FieldContext& context) {
	EditResult result;
	if (field.attributes.hideInInspector)
		return result;
	ImGui::PushID(field.name.c_str());
	const std::string label = niceName(field.name);
	void* value = field.getAddress(object);
	if (field.attributes.readOnly)
		ImGui::BeginDisabled();

	if (field.kind == FieldKind::Array) {
		// Diziler: eleman sayısı + her eleman kendi satırında.
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::AlignTextToFramePadding();
		const bool marked = context.isOverridden(field.name);
		if (marked)
			ImGui::PushStyleColor(ImGuiCol_Text, Gui::PrefabColor);
		const bool open = ImGui::TreeNodeEx(label.c_str(), ImGuiTreeNodeFlags_SpanAllColumns);
		if (marked)
			ImGui::PopStyleColor();
		if (!field.attributes.tooltip.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("%s", field.attributes.tooltip.c_str());
		ImGui::TableSetColumnIndex(1);
		int count = static_cast<int>(field.array.getSize(value));
		ImGui::SetNextItemWidth(-FLT_MIN);
		const bool resized = ImGui::InputInt("##count", &count, 1, 1);
		result.track(resized);
		if (resized) {
			field.array.resize(value, static_cast<size_t>(std::clamp(count, 0, 4096)));
			result.committed = true;
		}
		if (open) {
			for (size_t i = 0, size = field.array.getSize(value); i < size; ++i) {
				ImGui::PushID(static_cast<int>(i));
				Gui::property(std::format("Eleman {}", i).c_str());
				result |= drawValue(field.elementKind, field.array.getElement(value, i), field.elementSize, field.enumName, {}, context);
				ImGui::PopID();
			}
			ImGui::TreePop();
		}
	}
	else {
		Gui::property(label.c_str(), field.attributes.tooltip.c_str(), context.isOverridden(field.name));
		result |= drawValue(field.kind, value, field.size, field.enumName, field.attributes, context);
	}
	if (field.attributes.readOnly)
		ImGui::EndDisabled();
	ImGui::PopID();
	return result;
}

EditResult Catalyst::Editor::drawFields(const Reflection::TypeInfo& type, void* object, const FieldContext& context) {
	EditResult result;
	for (const FieldInfo& field : type.fields)
		result |= drawField(field, object, context);
	return result;
}
