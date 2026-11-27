#pragma once
#include "Events/Event.h"
#include "Core/Input/KeyCodes.h"

#include <cstdint>
#include <format>

namespace Catalyst {

	class CATALYST_API KeyEvent : public Event {
	public:
		KeyCode getKeyCode() const { return m_keyCode; }
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryInput | EventCategoryKeyboard)
	protected:
		explicit KeyEvent(KeyCode keyCode) : m_keyCode(keyCode) {}
		KeyCode m_keyCode;
	};

	class CATALYST_API KeyPressedEvent : public KeyEvent {
	public:
		KeyPressedEvent(KeyCode keyCode, bool isRepeat) : KeyEvent(keyCode), m_isRepeat(isRepeat) {}
		// Tuş basılı tutulduğunda işletim sisteminin ürettiği tekrar olayı mı?
		bool isRepeat() const { return m_isRepeat; }
		std::string toString() const override { return std::format("KeyPressed: {} (repeat = {})", m_keyCode, m_isRepeat); }

		CATALYST_EVENT_CLASS_TYPE(KeyPressed)
	private:
		bool m_isRepeat;
	};

	class CATALYST_API KeyReleasedEvent : public KeyEvent {
	public:
		explicit KeyReleasedEvent(KeyCode keyCode) : KeyEvent(keyCode) {}
		std::string toString() const override { return std::format("KeyReleased: {}", m_keyCode); }

		CATALYST_EVENT_CLASS_TYPE(KeyReleased)
	};

	// Metin girişi: klavye düzenine ve modifier'lara göre üretilmiş Unicode karakter (ImGui, metin kutuları).
	// Tuşun fiziksel konumunu değil, yazılan karakteri taşır.
	class CATALYST_API KeyTypedEvent : public Event {
	public:
		explicit KeyTypedEvent(uint32_t codepoint) : m_codepoint(codepoint) {}
		uint32_t getCodepoint() const { return m_codepoint; }
		std::string toString() const override { return std::format("KeyTyped: U+{:04X}", m_codepoint); }

		CATALYST_EVENT_CLASS_TYPE(KeyTyped)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryInput | EventCategoryKeyboard)
	private:
		uint32_t m_codepoint;
	};
}
