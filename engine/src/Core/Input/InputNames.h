#pragma once
#include "Core/Base.h"
#include "Catalyst/GamepadCodes.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/MouseCodes.h"

#include <optional>
#include <span>
#include <string_view>

// Tuşların, fare tuşlarının ve gamepad tuş/eksenlerinin adları: girdi ayarları dosyası (ProjectSettings/Input.yaml) ve
// editör bunları kullanır. Adlar koddaki sabitlerle aynıdır (Key::LeftShift -> "LeftShift", GamepadButton::A -> "A").
namespace Catalyst::InputNames {
	// Bilinmeyen kodda boş.
	CATALYST_API std::string_view key(KeyCode key);
	CATALYST_API std::optional<KeyCode> keyFromName(std::string_view name);
	// Adı olan bütün tuşlar (editörün listeleri için), koda göre sıralı.
	CATALYST_API std::span<const KeyCode> allKeys();

	CATALYST_API std::string_view mouseButton(MouseCode button);	// "Left", "Right", "Middle", "Button3"...
	CATALYST_API std::optional<MouseCode> mouseButtonFromName(std::string_view name);

	CATALYST_API std::string_view gamepadButton(GamepadButtonCode button);
	CATALYST_API std::optional<GamepadButtonCode> gamepadButtonFromName(std::string_view name);

	CATALYST_API std::string_view gamepadAxis(GamepadAxisCode axis);
	CATALYST_API std::optional<GamepadAxisCode> gamepadAxisFromName(std::string_view name);
}
