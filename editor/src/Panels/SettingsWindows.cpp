#include "Panels/SettingsWindows.h"
#include "Core/FileSystem/PathText.h"
#include "EditorContext.h"
#include "Core/Input/InputActions.h"
#include "Core/Input/InputNames.h"
#include "Core/Input/InputState.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSettings.h"
#include "Physics/PhysicsSettings.h"
#include "Scripting/ExternalEditor.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

void ProjectSettingsWindow::onImGuiRender(EditorContext& context) {
	// Başka bir panelin istediği sekme (Inspector'da "Katmanları düzenle...")
	if (!context.projectSettingsTab.empty()) {
		open = true;
		m_selectTab = context.projectSettingsTab;
		context.projectSettingsTab.clear();
		ImGui::SetWindowFocus(getTitle());
	}
	if (!open) {
		m_listenBinding = SIZE_MAX;
		return;
	}
	ImGui::SetNextWindowSize(ImVec2(760.0f, 480.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	if (ImGui::BeginTabBar("##projectSettings")) {
		if (ImGui::BeginTabItem(ICON_FA_GEAR "  Genel")) {
			drawGeneral(context);
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem(ICON_FA_GAMEPAD "  Girdi")) {
			drawInput(context);
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem(ICON_FA_ATOM "  Fizik", nullptr, m_selectTab == "Fizik" ? ImGuiTabItemFlags_SetSelected : 0)) {
			drawPhysics(context);
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem(ICON_FA_LAYER_GROUP "  Katmanlar", nullptr, m_selectTab == "Katmanlar" ? ImGuiTabItemFlags_SetSelected : 0)) {
			drawLayers(context);
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem(ICON_FA_VOLUME_HIGH "  Ses", nullptr, m_selectTab == "Ses" ? ImGuiTabItemFlags_SetSelected : 0)) {
			drawAudio(context);
			ImGui::EndTabItem();
		}
		m_selectTab.clear();
		ImGui::EndTabBar();
	}
	ImGui::End();
}

void ProjectSettingsWindow::drawGeneral(EditorContext& context) {
	Project& project = context.project;
	ProjectSettings& settings = project.getSettings();
	if (!ImGui::IsAnyItemActive())
		m_nameBuffer = settings.name;
	bool changed = false;
	if (Gui::beginProperties("##project")) {
		Gui::property("Ad");
		Gui::inputText("##name", m_nameBuffer);
		if (ImGui::IsItemDeactivatedAfterEdit() && !m_nameBuffer.empty()) {
			settings.name = m_nameBuffer;
			changed = true;
		}

		Gui::property("Başlangıç sahnesi", "Oyun açılınca yüklenen sahne (editör de son açık sahne yoksa bununla açılır).");
		const AssetMetadata* start = context.assets->getMetadata(settings.startScene);
		if (ImGui::BeginCombo("##startScene", start ? start->path.c_str() : "(yok)")) {
			for (const AssetMetadata* metadata : context.assets->getAssets()) {
				if (metadata->type != AssetType::Scene || !metadata->hasFile() || metadata->missing)
					continue;
				if (ImGui::Selectable(metadata->path.c_str(), metadata->id == settings.startScene)) {
					settings.startScene = metadata->id;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}

		Gui::property("Grafik API'si", "Editörün ve oyunun açıldığı API. Çalışırken değiştirmek için Grafik menüsü.");
		const char* apis[] = { "OpenGL", "Vulkan" };
		int api = settings.graphicsAPI == GraphicsAPI::Vulkan ? 1 : 0;
		if (ImGui::Combo("##api", &api, apis, IM_ARRAYSIZE(apis))) {
			settings.graphicsAPI = api == 1 ? GraphicsAPI::Vulkan : GraphicsAPI::OpenGL;
			changed = true;
		}

		Gui::property("Asset klasörü");
		ImGui::TextDisabled("%s", PathText::toGenericUtf8(settings.assetsDirectory).c_str());
		Gui::property("Proje dosyası");
		ImGui::TextDisabled("%s", PathText::toUtf8(project.getFilePath().filename()).c_str());
		Gui::endProperties();
	}
	if (changed) {
		std::string error;
		if (!project.save(&error))
			CATALYST_ERROR("Proje kaydedilemedi: {0}", error);
	}
}

bool ProjectSettingsWindow::keyPicker(const char* id, KeyCode& key, size_t binding, size_t slot, float width) {
	ImGui::PushID(id);
	bool changed = false;
	const bool listening = m_listenBinding == binding && m_listenSlot == slot;
	const std::string name(InputNames::key(key));
	const std::string label = listening ? std::string(ICON_FA_KEYBOARD "  Bir tuşa basın...") : (name.empty() ? std::string("(yok)") : name);
	if (ImGui::Button(label.c_str(), ImVec2(listening ? 0.0f : width, 0.0f))) {
		m_listenBinding = listening ? SIZE_MAX : binding;
		m_listenSlot = slot;
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Tıklayın, sonra atanacak tuşa basın (Escape: iptal).");
	if (listening) {
		const InputState& input = InputState::getGlobal();
		if (input.isKeyDown(Key::Escape)) {
			m_listenBinding = SIZE_MAX;
		}
		else {
			for (const KeyCode candidate : InputNames::allKeys()) {
				if (input.isKeyDown(candidate)) {
					key = candidate;
					m_listenBinding = SIZE_MAX;
					changed = true;
					break;
				}
			}
		}
	}
	ImGui::PopID();
	return changed;
}

namespace {
	const char* bindingLabel(InputBinding::Kind kind) {
		switch (kind) {
		case InputBinding::Kind::Key: return ICON_FA_KEYBOARD "  Tuş";
		case InputBinding::Kind::MouseButton: return ICON_FA_COMPUTER_MOUSE "  Fare tuşu";
		case InputBinding::Kind::GamepadButton: return ICON_FA_GAMEPAD "  Gamepad tuşu";
		case InputBinding::Kind::GamepadAxis: return ICON_FA_GAMEPAD "  Gamepad ekseni";
		case InputBinding::Kind::Keys: return ICON_FA_KEYBOARD "  Tuşlar";
		case InputBinding::Kind::GamepadStick: return ICON_FA_GAMEPAD "  Gamepad çubuğu";
		case InputBinding::Kind::MouseDelta: return ICON_FA_COMPUTER_MOUSE "  Fare hareketi";
		}
		return "";
	}

	template<typename Names>
	bool nameCombo(const char* id, uint16_t& code, size_t count, Names&& names) {
		bool changed = false;
		ImGui::SetNextItemWidth(150.0f);
		if (ImGui::BeginCombo(id, std::string(names(code)).c_str())) {
			for (uint16_t value = 0; value < count; ++value) {
				if (ImGui::Selectable(std::string(names(value)).c_str(), value == code)) {
					code = value;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		return changed;
	}
}

void ProjectSettingsWindow::drawInput(EditorContext& context) {
	// Düzenlenen kopya; her değişiklik hemen uygulanır (Play'deki oyun da görür) ve ProjectSettings/Input.yaml'a yazılır.
	std::vector<InputAction> actions = InputActions::get();
	bool changed = false;
	ImGui::TextDisabled("Oyun kodu: Input::isActionDown(\"Jump\"), Input::getActionVector(\"Move\")");

	// Sol: action'lar
	ImGui::BeginChild("##actions", ImVec2(200.0f, 0.0f), ImGuiChildFlags_Borders);
	for (size_t i = 0; i < actions.size(); ++i) {
		const char* icon = actions[i].type == InputActionType::Vector2 ? ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT
			: actions[i].type == InputActionType::Axis ? ICON_FA_ARROWS_LEFT_RIGHT : ICON_FA_CIRCLE_DOT;
		if (ImGui::Selectable(std::format("{}  {}##{}", icon, actions[i].name, i).c_str(), m_selectedAction == i)) {
			m_selectedAction = i;
			m_listenBinding = SIZE_MAX;
		}
	}
	ImGui::Spacing();
	if (ImGui::Button(ICON_FA_PLUS "  Action ekle")) {
		std::string name = "YeniAction";
		for (int n = 2; std::any_of(actions.begin(), actions.end(), [&](const InputAction& a) { return a.name == name; }); ++n)
			name = "YeniAction" + std::to_string(n);
		actions.push_back({ name, InputActionType::Button, {}, 0.2f });
		m_selectedAction = actions.size() - 1;
		changed = true;
	}
	if (ImGui::Button(ICON_FA_ROTATE_LEFT "  Varsayılanlar")) {
		actions = InputActions::getDefaults();
		m_selectedAction = 0;
		changed = true;
	}
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Move, Look, Jump, Fire, Sprint (yaptığınız değişiklikler silinir).");
	ImGui::EndChild();
	ImGui::SameLine();

	// Sağ: seçili action
	ImGui::BeginChild("##action", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
	if (m_selectedAction < actions.size()) {
		InputAction& action = actions[m_selectedAction];
		if (!ImGui::IsAnyItemActive())
			m_actionNameBuffer = action.name;
		if (Gui::beginProperties("##actionProperties")) {
			Gui::property("Ad", "Oyun kodu action'ı bu adla sorgular.");
			Gui::inputText("##actionName", m_actionNameBuffer);
			if (ImGui::IsItemDeactivatedAfterEdit() && !m_actionNameBuffer.empty() && m_actionNameBuffer != action.name
				&& std::none_of(actions.begin(), actions.end(), [&](const InputAction& a) { return a.name == m_actionNameBuffer; })) {
				action.name = m_actionNameBuffer;
				changed = true;
			}
			Gui::property("Tür", "Button: basılı mı (Jump). Axis: tek eksen -1..1. Vector2: iki eksen (Move, Look).");
			const char* types[] = { "Button", "Axis", "Vector2" };
			int type = static_cast<int>(action.type);
			if (ImGui::Combo("##type", &type, types, IM_ARRAYSIZE(types))) {
				action.type = static_cast<InputActionType>(type);
				changed = true;
			}
			Gui::property("Ölü bölge", "Çubuk ve eksenlerde bundan küçük sapma yok sayılır.");
			changed |= ImGui::SliderFloat("##deadZone", &action.deadZone, 0.0f, 0.9f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			Gui::endProperties();
		}

		ImGui::SeparatorText("Bağlamalar");
		size_t remove = SIZE_MAX;
		for (size_t b = 0; b < action.bindings.size(); ++b) {
			InputBinding& binding = action.bindings[b];
			ImGui::PushID(static_cast<int>(b));
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(bindingLabel(binding.kind));
			ImGui::SameLine(150.0f);
			switch (binding.kind) {
			case InputBinding::Kind::Key:
				changed |= keyPicker("##key", binding.code, b, 0);
				break;
			case InputBinding::Kind::Keys: {
				const bool vector = action.type == InputActionType::Vector2;
				const char* parts[] = { vector ? "yukarı" : "negatif", vector ? "aşağı" : "pozitif", "sol", "sağ" };
				for (size_t k = 0; k < (vector ? 4u : 2u); ++k) {
					if (k > 0)
						ImGui::SameLine();
					changed |= keyPicker(parts[k], binding.keys[k], b, k, 52.0f);
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) && !(m_listenBinding == b && m_listenSlot == k))
						ImGui::SetTooltip("%s", parts[k]);
				}
				break;
			}
			case InputBinding::Kind::MouseButton:
				changed |= nameCombo("##mouse", binding.code, Mouse::ButtonCount, [](uint16_t value) { return InputNames::mouseButton(value); });
				break;
			case InputBinding::Kind::GamepadButton:
				changed |= nameCombo("##button", binding.code, GamepadButton::Count,
					[](uint16_t value) { return InputNames::gamepadButton(static_cast<GamepadButtonCode>(value)); });
				break;
			case InputBinding::Kind::GamepadAxis:
				changed |= nameCombo("##axis", binding.code, GamepadAxis::Count,
					[](uint16_t value) { return InputNames::gamepadAxis(static_cast<GamepadAxisCode>(value)); });
				break;
			case InputBinding::Kind::GamepadStick:
				changed |= nameCombo("##stick", binding.code, 2, [](uint16_t value) { return std::string_view(value == 1 ? "Sağ" : "Sol"); });
				break;
			case InputBinding::Kind::MouseDelta:
				ImGui::TextDisabled("frame başına piksel");
				break;
			}
			if (binding.kind != InputBinding::Kind::Key && binding.kind != InputBinding::Kind::MouseButton && binding.kind != InputBinding::Kind::GamepadButton) {
				ImGui::SameLine();
				ImGui::SetNextItemWidth(70.0f);
				changed |= ImGui::DragFloat("##scale", &binding.scale, 0.01f, -10.0f, 10.0f, "x%.2f");
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					ImGui::SetTooltip("Çarpan (-1: ters çevir; fare hareketinde hassasiyet).");
			}
			ImGui::SameLine();
			if (ImGui::SmallButton(ICON_FA_TRASH))
				remove = b;
			ImGui::PopID();
		}
		if (remove < action.bindings.size()) {
			action.bindings.erase(action.bindings.begin() + static_cast<std::ptrdiff_t>(remove));
			m_listenBinding = SIZE_MAX;
			changed = true;
		}
		if (ImGui::Button(ICON_FA_PLUS "  Bağlama ekle"))
			ImGui::OpenPopup("##addBinding");
		if (ImGui::BeginPopup("##addBinding")) {
			using Kind = InputBinding::Kind;
			const auto add = [&](InputBinding binding) {
				action.bindings.push_back(binding);
				changed = true;
			};
			if (ImGui::MenuItem(bindingLabel(Kind::Key)))
				add({ Kind::Key, Key::Space, {}, 1.0f });
			if (ImGui::MenuItem(action.type == InputActionType::Vector2 ? ICON_FA_KEYBOARD "  Tuşlar (WASD gibi)" : ICON_FA_KEYBOARD "  İki tuş (negatif / pozitif)"))
				add({ Kind::Keys, 0, { Key::W, Key::S, Key::A, Key::D }, 1.0f });
			if (ImGui::MenuItem(bindingLabel(Kind::MouseButton)))
				add({ Kind::MouseButton, Mouse::ButtonLeft, {}, 1.0f });
			if (ImGui::MenuItem(bindingLabel(Kind::MouseDelta)))
				add({ Kind::MouseDelta, 0, {}, 0.1f });
			if (ImGui::MenuItem(bindingLabel(Kind::GamepadButton)))
				add({ Kind::GamepadButton, GamepadButton::A, {}, 1.0f });
			if (ImGui::MenuItem(bindingLabel(Kind::GamepadAxis)))
				add({ Kind::GamepadAxis, GamepadAxis::LeftX, {}, 1.0f });
			if (ImGui::MenuItem(bindingLabel(Kind::GamepadStick)))
				add({ Kind::GamepadStick, 0, {}, 1.0f });
			ImGui::EndPopup();
		}

		ImGui::Spacing();
		ImGui::Separator();
		if (ImGui::Button(ICON_FA_TRASH "  Action'ı sil")) {
			actions.erase(actions.begin() + static_cast<std::ptrdiff_t>(m_selectedAction));
			m_selectedAction = actions.empty() ? 0 : std::min(m_selectedAction, actions.size() - 1);
			m_listenBinding = SIZE_MAX;
			changed = true;
		}
		// Bağlı gamepad'ler (deneme kolaylığı)
		ImGui::SameLine();
		int connected = 0;
		for (int index = 0; index < InputState::MaxGamepads; ++index)
			connected += InputState::getGlobal().isGamepadConnected(index) ? 1 : 0;
		ImGui::TextDisabled("%s  %d gamepad bağlı", ICON_FA_GAMEPAD, connected);
	}
	ImGui::EndChild();

	if (changed) {
		InputActions::set(std::move(actions));
		std::string error;
		if (!InputActions::save(context.project.getRoot() / InputActions::SettingsFile, &error))
			CATALYST_ERROR("Girdi ayarları kaydedilemedi: {0}", error);
	}
}

void ProjectSettingsWindow::drawPhysics(EditorContext& context) {
	// Düzenlenen kopya; değişiklik hemen kaydedilir, bir sonraki Play'de (ve Simulate'te) geçerli olur.
	PhysicsSettings settings = PhysicsSettings::getProject();
	bool changed = false;
	ImGui::TextDisabled("Play'e basınca geçerli olur. Oyun kodundan: Physics::setGravity(...)");
	if (Gui::beginProperties("##physics")) {
		Gui::property("Yerçekimi", "m/sn² (dünyada; varsayılan 0, -9.81, 0)");
		changed |= ImGui::DragFloat3("##gravity", &settings.gravity.x, 0.05f, -100.0f, 100.0f, "%.2f");

		Gui::property("Adım sıklığı", "Saniyedeki fizik adımı (onFixedUpdate da bu sıklıkla). Yüksek değer daha doğru, daha pahalı.");
		int rate = static_cast<int>(std::lround(1.0f / settings.fixedTimestep));
		if (ImGui::SliderInt("##rate", &rate, 20, 240, "%d Hz")) {
			settings.fixedTimestep = 1.0f / static_cast<float>(std::clamp(rate, 20, 240));
			changed = true;
		}

		Gui::property("Frame başına en çok adım", "Yavaş bir frame'de en çok bu kadar adım atılır; fazlası atlanır (oyun yavaşlar ama donmaz).");
		changed |= ImGui::SliderInt("##steps", &settings.maxStepsPerFrame, 1, 16);
		Gui::endProperties();
	}

	// Çarpışma matrisi: yalnızca adı olan katmanlar (Unity'deki üçgen tablo).
	ImGui::SeparatorText("Katman çarpışma matrisi");
	ImGui::TextDisabled("İşaretli çiftler çarpışır. Katman adları Katmanlar sekmesinde.");
	std::vector<int> layers;
	for (int layer = 0; layer < LayerMask::Count; ++layer) {
		if (!Layers::getName(layer).empty())
			layers.push_back(layer);
	}
	const int count = static_cast<int>(layers.size());
	if (ImGui::BeginTable("##matrix", count + 1, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollX)) {
		ImGui::TableSetupColumn("##names");
		for (int column = 0; column < count; ++column)
			ImGui::TableSetupColumn(std::to_string(layers[column]).c_str());
		ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
		for (int column = 0; column < count; ++column) {
			ImGui::TableSetColumnIndex(column + 1);
			ImGui::TextUnformatted(std::to_string(layers[column]).c_str());
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
				ImGui::SetTooltip("%s", Layers::getName(layers[column]).c_str());
		}
		for (int row = 0; row < count; ++row) {
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::AlignTextToFramePadding();
			ImGui::Text("%d: %s", layers[row], Layers::getName(layers[row]).c_str());
			for (int column = row; column < count; ++column) {
				ImGui::TableSetColumnIndex(column + 1);
				bool collide = settings.canCollide(layers[row], layers[column]);
				ImGui::PushID(row * LayerMask::Count + column);
				if (ImGui::Checkbox("##pair", &collide)) {
					settings.setCollision(layers[row], layers[column], collide);
					changed = true;
				}
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					ImGui::SetTooltip("%s - %s", Layers::getName(layers[row]).c_str(), Layers::getName(layers[column]).c_str());
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
	}
	if (changed) {
		PhysicsSettings::setProject(settings);
		std::string error;
		if (!PhysicsSettings::save(context.project.getRoot() / PhysicsSettings::SettingsFile, &error))
			CATALYST_ERROR("Fizik ayarları kaydedilemedi: {0}", error);
	}
}

void ProjectSettingsWindow::drawAudio(EditorContext& context) {
	// Grupların başlangıç seviyeleri: hemen kaydedilir; oyun her başladığında bunlarla başlar.
	AudioSettings settings = AudioSettings::getProject();
	bool changed = false;
	ImGui::TextDisabled("Ses gruplarının başlangıç seviyeleri. Oyun kodundan: Audio::setVolume(AudioGroup::Music, 0.5f)");
	if (Gui::beginProperties("##audio")) {
		constexpr ImGuiSliderFlags Flags = ImGuiSliderFlags_AlwaysClamp;
		Gui::property("Ana ses", "Oyunun bütün sesleri (Master).");
		changed |= ImGui::SliderFloat("##master", &settings.masterVolume, 0.0f, 1.0f, "%.2f", Flags);
		Gui::property("Müzik", "Grubu Music olan ses kaynakları.");
		changed |= ImGui::SliderFloat("##music", &settings.musicVolume, 0.0f, 1.0f, "%.2f", Flags);
		Gui::property("Efektler", "Grubu Effects olan ses kaynakları (varsayılan grup) ve Audio::playClipAtPoint.");
		changed |= ImGui::SliderFloat("##effects", &settings.effectsVolume, 0.0f, 1.0f, "%.2f", Flags);
		Gui::endProperties();
	}
	ImGui::Spacing();
	if (AudioEngine::hasDevice())
		ImGui::TextDisabled(ICON_FA_VOLUME_HIGH "  Ses çıkışı: %u Hz, %u kanal", AudioEngine::getSampleRate(), AudioEngine::getChannels());
	else
		Gui::hint(ICON_FA_VOLUME_XMARK "  Ses kartı açılamadı: oyun sessiz çalışır.");
	if (changed) {
		AudioSettings::setProject(settings);
		if (context.isEditing())
			AudioEngine::applySettings(settings);
		std::string error;
		if (!AudioSettings::save(context.project.getRoot() / AudioSettings::SettingsFile, &error))
			CATALYST_ERROR("Ses ayarları kaydedilemedi: {0}", error);
	}
}

void ProjectSettingsWindow::drawLayers(EditorContext& context) {
	ImGui::TextDisabled("Oyun kodu: LayerMask::get(\"Player\"), entity.setLayer(LayerMask::nameToLayer(\"Player\"))");
	const Layers::Names& names = Layers::get();
	if (!ImGui::IsAnyItemActive()) {
		for (int i = 0; i < LayerMask::Count; ++i)
			m_layerBuffers[i] = names[i];
	}
	bool changed = false;
	Layers::Names edited = names;
	if (Gui::beginProperties("##layers")) {
		for (int i = 0; i < LayerMask::Count; ++i) {
			const std::string label = std::format("Katman {}", i);
			Gui::property(label.c_str(), Layers::isBuiltin(i) ? "Hazır katman: adı değişmez." : nullptr);
			ImGui::PushID(i);
			ImGui::BeginDisabled(Layers::isBuiltin(i));
			Gui::inputText("##name", m_layerBuffers[i]);
			ImGui::EndDisabled();
			if (ImGui::IsItemDeactivatedAfterEdit() && m_layerBuffers[i] != names[i]) {
				const int existing = Layers::find(m_layerBuffers[i]);
				if (existing >= 0 && existing != i)
					CATALYST_WARN("'{0}' adı zaten {1}. katmanın; değiştirilmedi.", m_layerBuffers[i], existing);
				else {
					edited[i] = m_layerBuffers[i];
					changed = true;
				}
			}
			ImGui::PopID();
		}
		Gui::endProperties();
	}
	if (changed) {
		Layers::set(edited);
		std::string error;
		if (!Layers::save(context.project.getRoot() / Layers::SettingsFile, &error))
			CATALYST_ERROR("Katman ayarları kaydedilemedi: {0}", error);
	}
}

void PreferencesWindow::onImGuiRender(EditorContext& /*context*/) {
	if (!open)
		return;
	ImGui::SetNextWindowSize(ImVec2(560.0f, 480.0f), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(getTitle(), &open)) {
		ImGui::End();
		return;
	}
	bool changed = false;
	if (Gui::beginProperties("##preferences")) {
		Gui::property("Arayüz ölçeği", "Yazı tipi ve boşluklar (yüksek çözünürlüklü ekranlar). Editör yeniden açılınca uygulanır.");
		if (ImGui::SliderFloat("##scale", &m_preferences.uiScale, 0.75f, 2.0f, "%.2fx")) {
			m_preferences.uiScale = std::clamp(m_preferences.uiScale, 0.75f, 2.0f);
			changed = true;
		}
		Gui::property("Play'de konsolu temizle");
		if (ImGui::Checkbox("##clearOnPlay", &m_clearConsoleOnPlay)) {
			m_preferences.clearConsoleOnPlay = m_clearConsoleOnPlay;
			changed = true;
		}
		Gui::property("Script düzenleyici", "Script'e çift tıklayınca ve Konsol'daki derleme hatasına çift tıklayınca açılan program.");
		const ExternalEditorKind current = ExternalEditor::fromString(m_preferences.externalEditor).value_or(ExternalEditor::getDefault());
		if (ImGui::BeginCombo("##externalEditor", ExternalEditor::getName(current))) {
			for (const ExternalEditorKind kind : { ExternalEditorKind::VisualStudio, ExternalEditorKind::VisualStudioCode, ExternalEditorKind::System }) {
				const bool available = ExternalEditor::find(kind).has_value();
				const std::string label = std::string(ExternalEditor::getName(kind)) + (available ? "" : "  (bulunamadı)");
				if (ImGui::Selectable(label.c_str(), kind == current, available ? 0 : ImGuiSelectableFlags_Disabled)) {
					m_preferences.externalEditor = std::string(ExternalEditor::toString(kind));
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		Gui::endProperties();
	}
	ImGui::SeparatorText("Kısayollar");
	static const char* shortcuts[][2] = {
		{ "Ctrl+N / Ctrl+O", "Yeni sahne / sahne aç" },
		{ "Ctrl+S / Ctrl+Shift+S", "Kaydet / farklı kaydet" },
		{ "Ctrl+Z / Ctrl+Y", "Geri al / yinele" },
		{ "Ctrl+C / Ctrl+V / Ctrl+D", "Kopyala / yapıştır / çoğalt" },
		{ "Delete, F2", "Sil, yeniden adlandır" },
		{ "F", "Seçili nesneye odaklan" },
		{ "W / E / R / Q", "Taşı / döndür / ölçekle / gizmo yok" },
		{ "Ctrl (sürüklerken)", "Yapış (snap)" },
		{ "Ctrl+P / Ctrl+Shift+P", "Oynat-durdur / duraklat" },
		{ "Sağ tık + WASD/QE", "Sahnede uç (Shift hızlı, tekerlek hız)" },
		{ "Alt + sol tık, orta tık, tekerlek", "Yörünge, kaydır, yakınlaş" },
	};
	if (ImGui::BeginTable("##shortcuts", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
		for (const auto& [keys, action] : shortcuts) {
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::TextUnformatted(keys);
			ImGui::TableSetColumnIndex(1);
			ImGui::TextDisabled("%s", action);
		}
		ImGui::EndTable();
	}
	if (changed)
		m_preferences.save();
	ImGui::End();
}
