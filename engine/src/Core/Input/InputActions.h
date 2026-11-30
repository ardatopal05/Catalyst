#pragma once
#include "Core/Base.h"
#include "Catalyst/KeyCodes.h"

#include <glm/vec2.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	class InputState;

	// Input action'ları (roadmap 9.2): oyun kodu tuşları değil anlamları sorgular ("Jump" -> Space ya da gamepad A;
	// "Move" -> WASD, oklar ya da sol çubuk). Proje ayarı: ProjectSettings/Input.yaml; editörde Proje Ayarları > Girdi.
	enum class InputActionType : uint8_t {
		Button,		// basılı / değil (değer 0..1; tetikler yarıdan sonra basılı)
		Axis,		// tek eksen -1..1 (ör. A/D ya da çubuğun X'i)
		Vector2,	// iki eksen (ör. WASD ya da çubuk): x sağ, y yukarı/ileri; boyu en çok 1
	};

	// Bir action'ı tetikleyen tek bir girdi.
	struct InputBinding {
		enum class Kind : uint8_t {
			Key,			// code: KeyCode
			MouseButton,	// code: MouseCode
			GamepadButton,	// code: GamepadButtonCode (herhangi bir bağlı gamepad)
			GamepadAxis,	// code: GamepadAxisCode (tetik ya da çubuğun tek ekseni)
			Keys,			// keys: Vector2'de yukarı, aşağı, sol, sağ; Axis'te negatif, pozitif (ilk ikisi)
			GamepadStick,	// code: 0 sol çubuk, 1 sağ çubuk
			MouseDelta,		// bu frame'deki fare hareketi (piksel; y yukarı pozitif)
		};
		Kind kind = Kind::Key;
		uint16_t code = 0;
		std::array<KeyCode, 4> keys{};
		float scale = 1.0f;		// değerle çarpılır (-1: ters çevir; fare hareketinde hassasiyet)

		bool operator==(const InputBinding&) const = default;
	};

	struct InputAction {
		std::string name;
		InputActionType type = InputActionType::Button;
		std::vector<InputBinding> bindings;
		float deadZone = 0.2f;	// çubuk ve eksenlerde bundan küçük sapma yok sayılır (eski gamepad'lerin kayması)

		bool operator==(const InputAction&) const = default;
	};

	class CATALYST_API InputActions {
	public:
		static constexpr const char* SettingsFile = "ProjectSettings/Input.yaml";	// projenin köküne göre

		// Yeni projelerin action'ları: Move, Look, Jump, Fire, Sprint.
		static std::vector<InputAction> getDefaults();
		static void set(std::vector<InputAction> actions);
		static const std::vector<InputAction>& get();

		// Dosyadan. Dosya yoksa varsayılanlar (true); okunamazsa varsayılanlar, false ve error.
		static bool load(const std::filesystem::path& file, std::string* error = nullptr);
		static bool save(const std::filesystem::path& file, std::string* error = nullptr);
		static std::string serialize(const std::vector<InputAction>& actions);
		static std::optional<std::vector<InputAction>> deserialize(std::string_view text, std::string* error = nullptr);

		// Her frame, olaylardan ve gamepad yoklamasından sonra. enabled false: oyun girdi görmüyor (editör: Oyun görünümü
		// odakta değil); bütün action'lar bırakılmış sayılır.
		static void update(const InputState& input, bool enabled);

		// Sorgular. Tanımlı olmayan action: false / 0 (ilk sorguda uyarı).
		static bool isDown(std::string_view name);
		static bool isHeld(std::string_view name);
		static bool isUp(std::string_view name);
		static float getValue(std::string_view name);
		static glm::vec2 getVector(std::string_view name);
	};
}
