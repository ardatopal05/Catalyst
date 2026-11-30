#pragma once
#include "Core/Base.h"
#include "Catalyst/GamepadCodes.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/MouseCodes.h"

#include <glm/vec2.hpp>
#include <array>
#include <bitset>

namespace Catalyst {
	class Event;

	// Olaylarla beslenen, frame bazlı klavye/fare durumu.
	//
	//   Down  : bu frame'de basıldı (tek frame true)
	//   Held  : şu an basılı
	//   Up    : bu frame'de bırakıldı (tek frame true)
	//
	// Bir frame içinde basılıp bırakılan tuş da Down ve Up olarak görülür (hızlı dokunuşlar kaybolmaz).
	// Statik Input sınıfı bunun bir örneğini (getGlobal) kullanır. Faz 7'de editörde her bağlam (Game view, editör)
	// kendi InputState'ine sahip olabilecek; sınıfın statik olmaması bunun için.
	class CATALYST_API InputState {
	public:
		// Uygulamanın (Application'ın olaylarla beslediği) durumu; Input'un statik fonksiyonları bunu okur.
		static InputState& getGlobal();

		// Yeni frame: "bu frame" bayraklarını, fare delta'sını ve scroll'u sıfırlar. Olaylar işlenmeden önce çağrılır.
		void beginFrame();
		// Klavye/fare olaylarını durum tablosuna yansıtır; diğer olayları yok sayar. Olayı "handled" yapmaz.
		void onEvent(const Event& event);
		// Bütün basılı tuşları bırakılmış sayar (pencere odağı kaybedince takılı kalmasınlar diye).
		void releaseAll();

		bool isKeyDown(KeyCode key) const { return isValidKey(key) && m_keysPressedThisFrame.test(key); }
		bool isKeyHeld(KeyCode key) const { return isValidKey(key) && m_keysHeld.test(key); }
		bool isKeyUp(KeyCode key) const { return isValidKey(key) && m_keysReleasedThisFrame.test(key); }

		bool isMouseButtonDown(MouseCode button) const { return isValidButton(button) && m_buttonsPressedThisFrame.test(button); }
		bool isMouseButtonHeld(MouseCode button) const { return isValidButton(button) && m_buttonsHeld.test(button); }
		bool isMouseButtonUp(MouseCode button) const { return isValidButton(button) && m_buttonsReleasedThisFrame.test(button); }

		// Pencerenin sol üst köşesine göre, piksel.
		glm::vec2 getMousePosition() const { return m_mousePosition; }
		// Bu frame'de farenin toplam hareketi.
		glm::vec2 getMouseDelta() const { return m_mouseDelta; }
		// Bu frame'deki toplam scroll (y: dikey tekerlek).
		glm::vec2 getMouseScroll() const { return m_mouseScroll; }

		// Gamepad'ler (en çok MaxGamepads). Olaylarla değil, her frame yoklanarak güncellenir (Window::pollGamepads).
		static constexpr int MaxGamepads = 4;
		using GamepadButtons = std::array<bool, GamepadButton::Count>;
		using GamepadAxes = std::array<float, GamepadAxis::Count>;	// çubuklar -1..1 (yukarı pozitif), tetikler 0..1
		// Bu frame'in durumu: Down/Up bir önceki çağrıya göre. Bağlı değilse tuşlar bırakılmış, eksenler sıfır sayılır.
		void setGamepad(int index, bool connected, const GamepadButtons& buttons = {}, const GamepadAxes& axes = {});
		bool isGamepadConnected(int index) const { return isValidGamepad(index) && m_gamepads[static_cast<size_t>(index)].connected; }
		bool isGamepadButtonDown(GamepadButtonCode button, int index) const { return gamepadBit(&Gamepad::pressedThisFrame, button, index); }
		bool isGamepadButtonHeld(GamepadButtonCode button, int index) const { return gamepadBit(&Gamepad::held, button, index); }
		bool isGamepadButtonUp(GamepadButtonCode button, int index) const { return gamepadBit(&Gamepad::releasedThisFrame, button, index); }
		// Testler: yuvayı elle sürmek için (Window::pollGamepads simüle edilen yuvaya dokunmaz).
		void setGamepadSimulated(int index, bool simulated) {
			if (isValidGamepad(index))
				m_gamepads[static_cast<size_t>(index)].simulated = simulated;
		}
		bool isGamepadSimulated(int index) const { return isValidGamepad(index) && m_gamepads[static_cast<size_t>(index)].simulated; }
		float getGamepadAxis(GamepadAxisCode axis, int index) const {
			return isValidGamepad(index) && axis < GamepadAxis::Count ? m_gamepads[static_cast<size_t>(index)].axes[axis] : 0.0f;
		}

		// Olay sistemine bağlı olmadan durumu değiştirmek için (testler ve ileride oynatma/simülasyon).
		void pressKey(KeyCode key, bool isRepeat = false);
		void releaseKey(KeyCode key);
		void pressMouseButton(MouseCode button);
		void releaseMouseButton(MouseCode button);
		void moveMouse(glm::vec2 position);
		void scrollMouse(glm::vec2 offset);
	private:
		static bool isValidKey(KeyCode key) { return key < Key::Count; }
		static bool isValidButton(MouseCode button) { return button < Mouse::ButtonCount; }
		static bool isValidGamepad(int index) { return index >= 0 && index < MaxGamepads; }

		struct Gamepad {
			bool connected = false;
			bool simulated = false;
			std::bitset<GamepadButton::Count> held, pressedThisFrame, releasedThisFrame;
			GamepadAxes axes{};
		};
		bool gamepadBit(std::bitset<GamepadButton::Count> Gamepad::* bits, GamepadButtonCode button, int index) const {
			return isValidGamepad(index) && button < GamepadButton::Count && (m_gamepads[static_cast<size_t>(index)].*bits).test(button);
		}
		std::array<Gamepad, MaxGamepads> m_gamepads{};

		std::bitset<Key::Count> m_keysHeld, m_keysPressedThisFrame, m_keysReleasedThisFrame;
		std::bitset<Mouse::ButtonCount> m_buttonsHeld, m_buttonsPressedThisFrame, m_buttonsReleasedThisFrame;

		glm::vec2 m_mousePosition{ 0.0f };
		glm::vec2 m_mouseDelta{ 0.0f };
		glm::vec2 m_mouseScroll{ 0.0f };
		bool m_hasMousePosition = false;	// ilk hareket olayında dev bir delta oluşmasın
	};
}
