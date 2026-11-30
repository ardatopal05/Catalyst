#include "Core/Input/InputNames.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

using namespace Catalyst;

namespace {
	struct KeyName {
		KeyCode code;
		std::string_view name;
	};

	const std::vector<KeyName>& keyNames() {
		static const std::vector<KeyName> names = [] {
			std::vector<KeyName> result = {
				{ Key::Space, "Space" }, { Key::Apostrophe, "Apostrophe" }, { Key::Comma, "Comma" }, { Key::Minus, "Minus" },
				{ Key::Period, "Period" }, { Key::Slash, "Slash" }, { Key::Semicolon, "Semicolon" }, { Key::Equal, "Equal" },
				{ Key::LeftBracket, "LeftBracket" }, { Key::Backslash, "Backslash" }, { Key::RightBracket, "RightBracket" },
				{ Key::GraveAccent, "GraveAccent" }, { Key::World1, "World1" }, { Key::World2, "World2" },
				{ Key::Escape, "Escape" }, { Key::Enter, "Enter" }, { Key::Tab, "Tab" }, { Key::Backspace, "Backspace" },
				{ Key::Insert, "Insert" }, { Key::Delete, "Delete" }, { Key::Right, "Right" }, { Key::Left, "Left" },
				{ Key::Down, "Down" }, { Key::Up, "Up" }, { Key::PageUp, "PageUp" }, { Key::PageDown, "PageDown" },
				{ Key::Home, "Home" }, { Key::End, "End" }, { Key::CapsLock, "CapsLock" }, { Key::ScrollLock, "ScrollLock" },
				{ Key::NumLock, "NumLock" }, { Key::PrintScreen, "PrintScreen" }, { Key::Pause, "Pause" },
				{ Key::KPDecimal, "KPDecimal" }, { Key::KPDivide, "KPDivide" }, { Key::KPMultiply, "KPMultiply" },
				{ Key::KPSubtract, "KPSubtract" }, { Key::KPAdd, "KPAdd" }, { Key::KPEnter, "KPEnter" }, { Key::KPEqual, "KPEqual" },
				{ Key::LeftShift, "LeftShift" }, { Key::LeftControl, "LeftControl" }, { Key::LeftAlt, "LeftAlt" },
				{ Key::LeftSuper, "LeftSuper" }, { Key::RightShift, "RightShift" }, { Key::RightControl, "RightControl" },
				{ Key::RightAlt, "RightAlt" }, { Key::RightSuper, "RightSuper" }, { Key::Menu, "Menu" },
			};
			// Harfler, rakamlar ("D0".."D9"), F tuşları, numpad rakamları: adları sabitlerle aynı.
			static const std::array<std::string, 26> letters = [] {
				std::array<std::string, 26> text;
				for (size_t i = 0; i < text.size(); ++i)
					text[i] = std::string(1, static_cast<char>('A' + i));
				return text;
			}();
			static const std::array<std::string, 10> digits = { "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8", "D9" };
			static const std::array<std::string, 10> keypad = { "KP0", "KP1", "KP2", "KP3", "KP4", "KP5", "KP6", "KP7", "KP8", "KP9" };
			static const std::array<std::string, 25> functions = [] {
				std::array<std::string, 25> text;
				for (size_t i = 0; i < text.size(); ++i)
					text[i] = "F" + std::to_string(i + 1);
				return text;
			}();
			for (size_t i = 0; i < letters.size(); ++i)
				result.push_back({ static_cast<KeyCode>(Key::A + i), letters[i] });
			for (size_t i = 0; i < digits.size(); ++i)
				result.push_back({ static_cast<KeyCode>(Key::D0 + i), digits[i] });
			for (size_t i = 0; i < keypad.size(); ++i)
				result.push_back({ static_cast<KeyCode>(Key::KP0 + i), keypad[i] });
			for (size_t i = 0; i < functions.size(); ++i)
				result.push_back({ static_cast<KeyCode>(Key::F1 + i), functions[i] });
			std::sort(result.begin(), result.end(), [](const KeyName& a, const KeyName& b) { return a.code < b.code; });
			return result;
		}();
		return names;
	}

	constexpr std::array<std::string_view, GamepadButton::Count> GamepadButtonNames = {
		"A", "B", "X", "Y", "LeftBumper", "RightBumper", "Back", "Start", "Guide", "LeftThumb", "RightThumb",
		"DPadUp", "DPadRight", "DPadDown", "DPadLeft",
	};
	constexpr std::array<std::string_view, GamepadAxis::Count> GamepadAxisNames = {
		"LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger",
	};
	constexpr std::array<std::string_view, Mouse::ButtonCount> MouseButtonNames = {
		"Left", "Right", "Middle", "Button3", "Button4", "Button5", "Button6", "Button7",
	};

	template<size_t N>
	std::optional<uint16_t> indexOf(const std::array<std::string_view, N>& names, std::string_view name) {
		const auto it = std::find(names.begin(), names.end(), name);
		if (it == names.end())
			return std::nullopt;
		return static_cast<uint16_t>(it - names.begin());
	}
}

std::string_view InputNames::key(KeyCode key) {
	const std::vector<KeyName>& names = keyNames();
	const auto it = std::lower_bound(names.begin(), names.end(), key, [](const KeyName& entry, KeyCode code) { return entry.code < code; });
	return it != names.end() && it->code == key ? it->name : std::string_view();
}

std::optional<KeyCode> InputNames::keyFromName(std::string_view name) {
	for (const KeyName& entry : keyNames()) {
		if (entry.name == name)
			return entry.code;
	}
	return std::nullopt;
}

std::span<const KeyCode> InputNames::allKeys() {
	static const std::vector<KeyCode> codes = [] {
		std::vector<KeyCode> result;
		for (const KeyName& entry : keyNames())
			result.push_back(entry.code);
		return result;
	}();
	return codes;
}

std::string_view InputNames::mouseButton(MouseCode button) {
	return button < MouseButtonNames.size() ? MouseButtonNames[button] : std::string_view();
}

std::optional<MouseCode> InputNames::mouseButtonFromName(std::string_view name) {
	return indexOf(MouseButtonNames, name);
}

std::string_view InputNames::gamepadButton(GamepadButtonCode button) {
	return button < GamepadButtonNames.size() ? GamepadButtonNames[button] : std::string_view();
}

std::optional<GamepadButtonCode> InputNames::gamepadButtonFromName(std::string_view name) {
	const std::optional<uint16_t> index = indexOf(GamepadButtonNames, name);
	return index ? std::optional<GamepadButtonCode>(static_cast<GamepadButtonCode>(*index)) : std::nullopt;
}

std::string_view InputNames::gamepadAxis(GamepadAxisCode axis) {
	return axis < GamepadAxisNames.size() ? GamepadAxisNames[axis] : std::string_view();
}

std::optional<GamepadAxisCode> InputNames::gamepadAxisFromName(std::string_view name) {
	const std::optional<uint16_t> index = indexOf(GamepadAxisNames, name);
	return index ? std::optional<GamepadAxisCode>(static_cast<GamepadAxisCode>(*index)) : std::nullopt;
}
