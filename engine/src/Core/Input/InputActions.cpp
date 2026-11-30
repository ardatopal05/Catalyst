#include "Core/Input/InputActions.h"
#include "Core/Input/InputNames.h"
#include "Core/Input/InputState.h"
#include "Core/Log/EngineLog.h"
#include "Serialization/Yaml.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <unordered_map>

using namespace Catalyst;

namespace {
	struct ActionState {
		glm::vec2 value{ 0.0f };
		bool held = false;
		bool previous = false;
	};

	struct Registry {
		std::vector<InputAction> actions = InputActions::getDefaults();
		std::unordered_map<std::string, size_t> byName;
		std::vector<ActionState> states;
		std::set<std::string, std::less<>> warned;

		void rebuild() {
			byName.clear();
			for (size_t i = 0; i < actions.size(); ++i)
				byName.emplace(actions[i].name, i);
			states.assign(actions.size(), {});
		}
	};

	Registry& registry() {
		static Registry instance = [] {
			Registry r;
			r.rebuild();
			return r;
		}();
		return instance;
	}

	const ActionState* findState(std::string_view name) {
		Registry& r = registry();
		const auto it = r.byName.find(std::string(name));
		if (it != r.byName.end())
			return &r.states[it->second];
		if (r.warned.insert(std::string(name)).second)
			CATALYST_CORE_WARN("Input action '{0}' tanımlı değil (Proje Ayarları > Girdi).", name);
		return nullptr;
	}

	// Ölü bölgenin dışını 0..1'e yayar (çubuk tam itilince yine 1).
	float applyDeadZone(float value, float deadZone) {
		const float magnitude = std::abs(value);
		if (magnitude <= deadZone)
			return 0.0f;
		return std::copysign(std::min((magnitude - deadZone) / std::max(1.0f - deadZone, 1.0e-4f), 1.0f), value);
	}

	glm::vec2 applyRadialDeadZone(glm::vec2 value, float deadZone) {
		const float length = std::sqrt(value.x * value.x + value.y * value.y);
		if (length <= deadZone)
			return glm::vec2(0.0f);
		const float scaled = std::min((length - deadZone) / std::max(1.0f - deadZone, 1.0e-4f), 1.0f);
		return value * (scaled / length);
	}

	// En güçlü gamepad (birden fazla bağlıysa, hangisi kullanılıyorsa).
	template<typename Function>
	glm::vec2 strongestGamepad(const InputState& input, Function&& read) {
		glm::vec2 best(0.0f);
		for (int index = 0; index < InputState::MaxGamepads; ++index) {
			if (!input.isGamepadConnected(index))
				continue;
			const glm::vec2 value = read(index);
			if (value.x * value.x + value.y * value.y > best.x * best.x + best.y * best.y)
				best = value;
		}
		return best;
	}

	glm::vec2 evaluate(const InputBinding& binding, const InputAction& action, const InputState& input) {
		const float scale = binding.scale;
		switch (binding.kind) {
		case InputBinding::Kind::Key:
			return glm::vec2(input.isKeyHeld(binding.code) ? scale : 0.0f, 0.0f);
		case InputBinding::Kind::MouseButton:
			return glm::vec2(input.isMouseButtonHeld(binding.code) ? scale : 0.0f, 0.0f);
		case InputBinding::Kind::GamepadButton:
			return strongestGamepad(input, [&](int index) {
				return glm::vec2(input.isGamepadButtonHeld(static_cast<GamepadButtonCode>(binding.code), index) ? scale : 0.0f, 0.0f);
			});
		case InputBinding::Kind::GamepadAxis:
			return strongestGamepad(input, [&](int index) {
				return glm::vec2(applyDeadZone(input.getGamepadAxis(static_cast<GamepadAxisCode>(binding.code), index), action.deadZone) * scale, 0.0f);
			});
		case InputBinding::Kind::Keys: {
			const auto held = [&](size_t i) { return binding.keys[i] != 0 && input.isKeyHeld(binding.keys[i]) ? 1.0f : 0.0f; };
			if (action.type != InputActionType::Vector2)
				return glm::vec2((held(1) - held(0)) * scale, 0.0f);
			glm::vec2 value(held(3) - held(2), held(0) - held(1));
			const float length = std::sqrt(value.x * value.x + value.y * value.y);
			if (length > 1.0f)
				value /= length;	// çaprazda hızlanma olmasın
			return value * scale;
		}
		case InputBinding::Kind::GamepadStick:
			return strongestGamepad(input, [&](int index) {
				const bool right = binding.code == 1;
				const glm::vec2 stick(input.getGamepadAxis(right ? GamepadAxis::RightX : GamepadAxis::LeftX, index),
					input.getGamepadAxis(right ? GamepadAxis::RightY : GamepadAxis::LeftY, index));
				const glm::vec2 value = applyRadialDeadZone(stick, action.deadZone) * scale;
				return action.type == InputActionType::Vector2 ? value : glm::vec2(value.x, 0.0f);
			});
		case InputBinding::Kind::MouseDelta: {
			const glm::vec2 delta = input.getMouseDelta();
			return glm::vec2(delta.x, -delta.y) * scale;	// ekranda y aşağı; action'larda yukarı pozitif
		}
		}
		return glm::vec2(0.0f);
	}

	float magnitude(glm::vec2 value, InputActionType type) {
		return type == InputActionType::Vector2 ? std::sqrt(value.x * value.x + value.y * value.y) : std::abs(value.x);
	}

	// --- Dosya biçimi ---

	const char* typeName(InputActionType type) {
		switch (type) {
		case InputActionType::Axis: return "Axis";
		case InputActionType::Vector2: return "Vector2";
		default: return "Button";
		}
	}

	void writeBinding(YAML::Emitter& out, const InputBinding& binding) {
		out << YAML::Flow << YAML::BeginMap;
		switch (binding.kind) {
		case InputBinding::Kind::Key:
			out << YAML::Key << "key" << YAML::Value << std::string(InputNames::key(binding.code));
			break;
		case InputBinding::Kind::MouseButton:
			out << YAML::Key << "mouseButton" << YAML::Value << std::string(InputNames::mouseButton(binding.code));
			break;
		case InputBinding::Kind::GamepadButton:
			out << YAML::Key << "gamepadButton" << YAML::Value << std::string(InputNames::gamepadButton(static_cast<GamepadButtonCode>(binding.code)));
			break;
		case InputBinding::Kind::GamepadAxis:
			out << YAML::Key << "gamepadAxis" << YAML::Value << std::string(InputNames::gamepadAxis(static_cast<GamepadAxisCode>(binding.code)));
			break;
		case InputBinding::Kind::Keys: {
			out << YAML::Key << "keys" << YAML::Value << YAML::Flow << YAML::BeginSeq;
			for (const KeyCode key : binding.keys) {
				if (key != 0)
					out << std::string(InputNames::key(key));
			}
			out << YAML::EndSeq;
			break;
		}
		case InputBinding::Kind::GamepadStick:
			out << YAML::Key << "stick" << YAML::Value << (binding.code == 1 ? "Right" : "Left");
			break;
		case InputBinding::Kind::MouseDelta:
			out << YAML::Key << "mouseDelta" << YAML::Value << true;
			break;
		}
		if (binding.scale != 1.0f)
			out << YAML::Key << "scale" << YAML::Value << binding.scale;
		out << YAML::EndMap;
	}

	std::optional<InputBinding> readBinding(const YAML::Node& node, std::string& problem) {
		InputBinding binding;
		std::string text;
		if (Yaml::readKey(node, "key", text)) {
			const std::optional<KeyCode> key = InputNames::keyFromName(text);
			if (!key) {
				problem = std::format("bilinmeyen tuş '{}'", text);
				return std::nullopt;
			}
			binding.kind = InputBinding::Kind::Key;
			binding.code = *key;
		}
		else if (Yaml::readKey(node, "mouseButton", text)) {
			const std::optional<MouseCode> button = InputNames::mouseButtonFromName(text);
			if (!button) {
				problem = std::format("bilinmeyen fare tuşu '{}'", text);
				return std::nullopt;
			}
			binding.kind = InputBinding::Kind::MouseButton;
			binding.code = *button;
		}
		else if (Yaml::readKey(node, "gamepadButton", text)) {
			const std::optional<GamepadButtonCode> button = InputNames::gamepadButtonFromName(text);
			if (!button) {
				problem = std::format("bilinmeyen gamepad tuşu '{}'", text);
				return std::nullopt;
			}
			binding.kind = InputBinding::Kind::GamepadButton;
			binding.code = *button;
		}
		else if (Yaml::readKey(node, "gamepadAxis", text)) {
			const std::optional<GamepadAxisCode> axis = InputNames::gamepadAxisFromName(text);
			if (!axis) {
				problem = std::format("bilinmeyen gamepad ekseni '{}'", text);
				return std::nullopt;
			}
			binding.kind = InputBinding::Kind::GamepadAxis;
			binding.code = *axis;
		}
		else if (const YAML::Node keys = node["keys"]; keys && keys.IsSequence()) {
			binding.kind = InputBinding::Kind::Keys;
			for (size_t i = 0; i < keys.size() && i < binding.keys.size(); ++i) {
				std::string name;
				Yaml::read(keys[i], name);
				const std::optional<KeyCode> key = InputNames::keyFromName(name);
				if (!key) {
					problem = std::format("bilinmeyen tuş '{}'", name);
					return std::nullopt;
				}
				binding.keys[i] = *key;
			}
		}
		else if (Yaml::readKey(node, "stick", text)) {
			binding.kind = InputBinding::Kind::GamepadStick;
			binding.code = text == "Right" ? 1 : 0;
		}
		else if (node["mouseDelta"]) {
			binding.kind = InputBinding::Kind::MouseDelta;
		}
		else {
			problem = "bağlamanın türü anlaşılamadı";
			return std::nullopt;
		}
		Yaml::readKey(node, "scale", binding.scale);
		return binding;
	}

	InputBinding key(KeyCode code, float scale = 1.0f) { return { InputBinding::Kind::Key, code, {}, scale }; }
	InputBinding keys(KeyCode a, KeyCode b, KeyCode c = 0, KeyCode d = 0) { return { InputBinding::Kind::Keys, 0, { a, b, c, d }, 1.0f }; }
	InputBinding code(InputBinding::Kind kind, uint16_t value, float scale = 1.0f) { return { kind, value, {}, scale }; }
}

std::vector<InputAction> InputActions::getDefaults() {
	using Kind = InputBinding::Kind;
	return {
		{ "Move", InputActionType::Vector2, { keys(Key::W, Key::S, Key::A, Key::D), keys(Key::Up, Key::Down, Key::Left, Key::Right), code(Kind::GamepadStick, 0) }, 0.2f },
		// Fare: frame başına piksel x 0.1; çubuk: -1..1. Kamera script'i ikisini de "derece" gibi kullanabilir.
		{ "Look", InputActionType::Vector2, { code(Kind::MouseDelta, 0, 0.1f), code(Kind::GamepadStick, 1) }, 0.2f },
		{ "Jump", InputActionType::Button, { key(Key::Space), code(Kind::GamepadButton, GamepadButton::A) }, 0.2f },
		{ "Fire", InputActionType::Button, { code(Kind::MouseButton, Mouse::ButtonLeft), code(Kind::GamepadAxis, GamepadAxis::RightTrigger) }, 0.2f },
		{ "Sprint", InputActionType::Button, { key(Key::LeftShift), code(Kind::GamepadButton, GamepadButton::LeftThumb) }, 0.2f },
	};
}

void InputActions::set(std::vector<InputAction> actions) {
	Registry& r = registry();
	r.actions = std::move(actions);
	r.warned.clear();
	r.rebuild();
}

const std::vector<InputAction>& InputActions::get() {
	return registry().actions;
}

std::string InputActions::serialize(const std::vector<InputAction>& actions) {
	YAML::Emitter out;
	out << YAML::Comment("Catalyst girdi ayarları (Proje Ayarları > Girdi). Oyun kodu: Input::isActionDown(\"Jump\"), Input::getActionVector(\"Move\")");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << 1;
	out << YAML::Key << "actions" << YAML::Value << YAML::BeginSeq;
	for (const InputAction& action : actions) {
		out << YAML::BeginMap;
		out << YAML::Key << "name" << YAML::Value << YAML::DoubleQuoted << action.name;
		out << YAML::Key << "type" << YAML::Value << typeName(action.type);
		if (action.deadZone != 0.2f)
			out << YAML::Key << "deadZone" << YAML::Value << action.deadZone;
		out << YAML::Key << "bindings" << YAML::Value << YAML::BeginSeq;
		for (const InputBinding& binding : action.bindings)
			writeBinding(out, binding);
		out << YAML::EndSeq;
		out << YAML::EndMap;
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;
	return out.c_str();
}

std::optional<std::vector<InputAction>> InputActions::deserialize(std::string_view text, std::string* error) {
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return std::nullopt;
	const YAML::Node list = root->IsMap() ? (*root)["actions"] : YAML::Node();
	if (!list || !list.IsSequence()) {
		if (error)
			*error = "'actions' listesi yok";
		return std::nullopt;
	}
	std::vector<InputAction> actions;
	for (const YAML::Node& node : list) {
		InputAction action;
		if (!Yaml::readKey(node, "name", action.name) || action.name.empty()) {
			if (error)
				*error = "adı olmayan bir action";
			return std::nullopt;
		}
		std::string type;
		Yaml::readKey(node, "type", type);
		action.type = type == "Vector2" ? InputActionType::Vector2 : type == "Axis" ? InputActionType::Axis : InputActionType::Button;
		Yaml::readKey(node, "deadZone", action.deadZone);
		action.deadZone = std::clamp(action.deadZone, 0.0f, 0.95f);
		if (const YAML::Node bindings = node["bindings"]; bindings && bindings.IsSequence()) {
			for (const YAML::Node& entry : bindings) {
				std::string problem;
				if (const std::optional<InputBinding> binding = readBinding(entry, problem))
					action.bindings.push_back(*binding);
				else
					CATALYST_CORE_WARN("Girdi ayarları: '{0}' action'ında bir bağlama atlandı: {1}.", action.name, problem);
			}
		}
		actions.push_back(std::move(action));
	}
	return actions;
}

bool InputActions::load(const std::filesystem::path& file, std::string* error) {
	std::error_code ec;
	if (!std::filesystem::exists(file, ec)) {
		set(getDefaults());
		return true;
	}
	std::string text;
	{
		std::ifstream stream(file, std::ios::binary);
		text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
	}
	std::string problem;
	std::optional<std::vector<InputAction>> actions = deserialize(text, &problem);
	if (!actions) {
		CATALYST_CORE_ERROR("Girdi ayarları okunamadı ({0}): {1}; varsayılanlar kullanılıyor.", file.string(), problem);
		if (error)
			*error = problem;
		set(getDefaults());
		return false;
	}
	set(std::move(*actions));
	return true;
}

bool InputActions::save(const std::filesystem::path& file, std::string* error) {
	std::error_code ec;
	std::filesystem::create_directories(file.parent_path(), ec);
	return Yaml::writeFile(file, serialize(get()), error);
}

void InputActions::update(const InputState& input, bool enabled) {
	Registry& r = registry();
	for (size_t i = 0; i < r.actions.size(); ++i) {
		const InputAction& action = r.actions[i];
		ActionState& state = r.states[i];
		state.previous = state.held;
		glm::vec2 best(0.0f);
		float bestMagnitude = 0.0f;
		if (enabled) {
			for (const InputBinding& binding : action.bindings) {
				const glm::vec2 value = evaluate(binding, action, input);
				const float size = magnitude(value, action.type);
				if (size > bestMagnitude) {
					best = value;
					bestMagnitude = size;
				}
			}
		}
		if (action.type == InputActionType::Button)
			best = glm::vec2(std::min(std::abs(best.x), 1.0f), 0.0f);
		state.value = best;
		state.held = action.type == InputActionType::Button ? best.x >= 0.5f : bestMagnitude > 0.0f;
	}
}

bool InputActions::isDown(std::string_view name) {
	const ActionState* state = findState(name);
	return state && state->held && !state->previous;
}

bool InputActions::isHeld(std::string_view name) {
	const ActionState* state = findState(name);
	return state && state->held;
}

bool InputActions::isUp(std::string_view name) {
	const ActionState* state = findState(name);
	return state && !state->held && state->previous;
}

float InputActions::getValue(std::string_view name) {
	const ActionState* state = findState(name);
	return state ? state->value.x : 0.0f;
}

glm::vec2 InputActions::getVector(std::string_view name) {
	const ActionState* state = findState(name);
	return state ? state->value : glm::vec2(0.0f);
}
