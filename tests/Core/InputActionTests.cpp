#include <doctest/doctest.h>
#include "Catalyst/Input.h"
#include "Core/Input/GameInput.h"
#include "Core/Input/InputActions.h"
#include "Core/Input/InputNames.h"
#include "Core/Input/InputState.h"

#include <cmath>

using namespace Catalyst;

// Input v2 (roadmap 9.2): action'lar, gamepad, oyun girdisinin yönlendirilmesi.

namespace {
	// Her test kendi action'larıyla başlar ve sonunda varsayılanlara döner.
	struct ActionsScope {
		explicit ActionsScope(std::vector<InputAction> actions) { InputActions::set(std::move(actions)); }
		~ActionsScope() {
			InputActions::set(InputActions::getDefaults());
			GameInput::setRouting(true);
		}
	};

	InputState::GamepadAxes axes(float leftX, float leftY, float rightTrigger = 0.0f) {
		InputState::GamepadAxes values{};
		values[GamepadAxis::LeftX] = leftX;
		values[GamepadAxis::LeftY] = leftY;
		values[GamepadAxis::RightTrigger] = rightTrigger;
		return values;
	}
}

TEST_SUITE("InputActions") {
	TEST_CASE("tuş, fare ve gamepad adları iki yönde") {
		for (const KeyCode key : InputNames::allKeys()) {
			const std::string_view name = InputNames::key(key);
			REQUIRE_FALSE(name.empty());
			CHECK(InputNames::keyFromName(name) == key);
		}
		CHECK(InputNames::key(Key::W) == "W");
		CHECK(InputNames::key(Key::D7) == "D7");
		CHECK(InputNames::key(Key::F12) == "F12");
		CHECK(InputNames::key(Key::LeftShift) == "LeftShift");
		CHECK(InputNames::keyFromName("Space") == Key::Space);
		CHECK_FALSE(InputNames::keyFromName("Ş").has_value());
		CHECK(InputNames::mouseButtonFromName("Left") == Mouse::ButtonLeft);
		CHECK(InputNames::gamepadButtonFromName("RightBumper") == GamepadButton::RightBumper);
		CHECK(InputNames::gamepadAxis(GamepadAxis::RightTrigger) == "RightTrigger");
	}

	TEST_CASE("Vector2: WASD ve sol çubuk; çaprazda boy 1, ölü bölge, en güçlü bağlama") {
		ActionsScope scope(InputActions::getDefaults());
		InputState input;
		input.pressKey(Key::W);
		input.pressKey(Key::D);
		InputActions::update(input, true);
		glm::vec2 move = InputActions::getVector("Move");
		CHECK(move.x == doctest::Approx(std::sqrt(0.5f)));
		CHECK(move.y == doctest::Approx(std::sqrt(0.5f)));	// ileri pozitif
		CHECK(InputActions::isHeld("Move"));
		input.releaseKey(Key::W);
		input.releaseKey(Key::D);

		// Gamepad: sol çubuk, ölü bölgenin içi (0.1) yok sayılır, dışı 0..1'e yayılır.
		input.setGamepad(0, true, {}, axes(0.1f, 0.0f));
		InputActions::update(input, true);
		CHECK(InputActions::getVector("Move") == glm::vec2(0.0f));
		CHECK_FALSE(InputActions::isHeld("Move"));
		input.setGamepad(0, true, {}, axes(-1.0f, 0.0f));
		InputActions::update(input, true);
		CHECK(InputActions::getVector("Move").x == doctest::Approx(-1.0f));
		input.setGamepad(0, true, {}, axes(0.6f, 0.0f));
		InputActions::update(input, true);
		CHECK(InputActions::getVector("Move").x == doctest::Approx(0.5f));	// (0.6 - 0.2) / 0.8
		// Klavye ve çubuk birlikte: büyük olan kazanır.
		input.pressKey(Key::A);
		InputActions::update(input, true);
		CHECK(InputActions::getVector("Move").x == doctest::Approx(-1.0f));
	}

	TEST_CASE("Button: Down/Up bir kez; tetik yarıdan sonra basılı; gamepad tuşu") {
		ActionsScope scope(InputActions::getDefaults());
		InputState input;
		InputActions::update(input, true);
		CHECK_FALSE(InputActions::isDown("Jump"));
		input.setGamepad(0, true, InputState::GamepadButtons{ true }, {});	// A
		InputActions::update(input, true);
		CHECK(InputActions::isDown("Jump"));
		CHECK(InputActions::isHeld("Jump"));
		InputActions::update(input, true);
		CHECK_FALSE(InputActions::isDown("Jump"));	// yalnızca basıldığı frame
		CHECK(InputActions::isHeld("Jump"));
		input.setGamepad(0, true, {}, {});
		InputActions::update(input, true);
		CHECK(InputActions::isUp("Jump"));
		CHECK_FALSE(InputActions::isHeld("Jump"));

		input.setGamepad(0, true, {}, axes(0.0f, 0.0f, 0.4f));
		InputActions::update(input, true);
		CHECK(InputActions::getValue("Fire") == doctest::Approx(0.25f));	// (0.4 - 0.2) / 0.8
		CHECK_FALSE(InputActions::isHeld("Fire"));
		input.setGamepad(0, true, {}, axes(0.0f, 0.0f, 1.0f));
		InputActions::update(input, true);
		CHECK(InputActions::isDown("Fire"));
		input.setGamepad(0, false);
		input.pressMouseButton(Mouse::ButtonLeft);
		InputActions::update(input, true);
		CHECK(InputActions::isHeld("Fire"));
	}

	TEST_CASE("Axis: iki tuş (negatif/pozitif), çarpan; oyun girdi görmüyorsa hepsi bırakılmış") {
		InputBinding keys{ InputBinding::Kind::Keys, 0, { Key::A, Key::D }, 1.0f };
		InputBinding inverted{ InputBinding::Kind::GamepadAxis, GamepadAxis::LeftX, {}, -1.0f };
		ActionsScope scope({ { "Steer", InputActionType::Axis, { keys, inverted }, 0.2f } });
		InputState input;
		input.pressKey(Key::D);
		InputActions::update(input, true);
		CHECK(InputActions::getValue("Steer") == doctest::Approx(1.0f));
		input.releaseKey(Key::D);
		input.setGamepad(1, true, {}, axes(1.0f, 0.0f));	// ikinci gamepad de sayılır
		InputActions::update(input, true);
		CHECK(InputActions::getValue("Steer") == doctest::Approx(-1.0f));
		InputActions::update(input, false);	// editör: Oyun görünümü odakta değil
		CHECK(InputActions::getValue("Steer") == 0.0f);
		CHECK(InputActions::isUp("Steer"));
		CHECK(InputActions::getValue("Bilinmeyen") == 0.0f);
	}

	TEST_CASE("Input.yaml: yazılıp okununca aynı; bozuk bağlama atlanır") {
		const std::vector<InputAction> defaults = InputActions::getDefaults();
		const std::string text = InputActions::serialize(defaults);
		CHECK(text.find("keys: [W, S, A, D]") != std::string::npos);
		CHECK(text.find("gamepadButton: A") != std::string::npos);
		const std::optional<std::vector<InputAction>> read = InputActions::deserialize(text);
		REQUIRE(read.has_value());
		CHECK(*read == defaults);

		const std::optional<std::vector<InputAction>> partial = InputActions::deserialize(R"(actions:
  - name: Dash
    type: Button
    deadZone: 5
    bindings: [ { key: Q }, { key: Bilinmeyen }, { gamepadButton: RightBumper } ]
)");
		REQUIRE(partial.has_value());
		REQUIRE(partial->size() == 1);
		CHECK(partial->front().bindings.size() == 2);
		CHECK(partial->front().deadZone == doctest::Approx(0.95f));	// sınırlanır
		CHECK_FALSE(InputActions::deserialize("actions: 3").has_value());
	}

	TEST_CASE("oyun girdisinin yönlendirilmesi: kapalıyken tuşlar görünmez, fare konumu görüntüye göre") {
		ActionsScope scope(InputActions::getDefaults());
		InputState& global = InputState::getGlobal();
		global.pressKey(Key::K);
		global.moveMouse({ 300.0f, 200.0f });
		GameInput::setRouting(true, { 100.0f, 50.0f });
		CHECK(Input::isKeyHeld(Key::K));
		CHECK(Input::getMousePosition() == Vector2(200.0f, 150.0f));
		GameInput::setRouting(false, { 100.0f, 50.0f });
		CHECK_FALSE(Input::isKeyHeld(Key::K));
		CHECK(Input::getMouseMovement() == Vector2::zero);
		global.releaseKey(Key::K);
		global.beginFrame();
	}
}
