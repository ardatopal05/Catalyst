#pragma once
#include "Core/Base.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/MouseCodes.h"

#include <glm/vec2.hpp>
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

		std::bitset<Key::Count> m_keysHeld, m_keysPressedThisFrame, m_keysReleasedThisFrame;
		std::bitset<Mouse::ButtonCount> m_buttonsHeld, m_buttonsPressedThisFrame, m_buttonsReleasedThisFrame;

		glm::vec2 m_mousePosition{ 0.0f };
		glm::vec2 m_mouseDelta{ 0.0f };
		glm::vec2 m_mouseScroll{ 0.0f };
		bool m_hasMousePosition = false;	// ilk hareket olayında dev bir delta oluşmasın
	};
}
