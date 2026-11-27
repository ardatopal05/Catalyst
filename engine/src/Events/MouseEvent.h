#pragma once
#include "Events/Event.h"
#include "Core/Input/MouseCodes.h"

#include <format>

namespace Catalyst {

	class CATALYST_API MouseMovedEvent : public Event {
	public:
		MouseMovedEvent(float x, float y) : m_mouseX(x), m_mouseY(y) {}
		float getX() const { return m_mouseX; }
		float getY() const { return m_mouseY; }
		std::string toString() const override { return std::format("MouseMoved: {}, {}", m_mouseX, m_mouseY); }

		CATALYST_EVENT_CLASS_TYPE(MouseMoved)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryInput | EventCategoryMouse)
	private:
		float m_mouseX, m_mouseY;
	};

	class CATALYST_API MouseScrolledEvent : public Event {
	public:
		MouseScrolledEvent(float xOffset, float yOffset) : m_xOffset(xOffset), m_yOffset(yOffset) {}
		float getXOffset() const { return m_xOffset; }
		float getYOffset() const { return m_yOffset; }
		std::string toString() const override { return std::format("MouseScrolled: {}, {}", m_xOffset, m_yOffset); }

		CATALYST_EVENT_CLASS_TYPE(MouseScrolled)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryInput | EventCategoryMouse)
	private:
		float m_xOffset, m_yOffset;
	};

	class CATALYST_API MouseButtonEvent : public Event {
	public:
		MouseCode getMouseButton() const { return m_button; }
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryInput | EventCategoryMouse | EventCategoryMouseButton)
	protected:
		explicit MouseButtonEvent(MouseCode button) : m_button(button) {}
		MouseCode m_button;
	};

	class CATALYST_API MouseButtonPressedEvent : public MouseButtonEvent {
	public:
		explicit MouseButtonPressedEvent(MouseCode button) : MouseButtonEvent(button) {}
		std::string toString() const override { return std::format("MouseButtonPressed: {}", m_button); }

		CATALYST_EVENT_CLASS_TYPE(MouseButtonPressed)
	};

	class CATALYST_API MouseButtonReleasedEvent : public MouseButtonEvent {
	public:
		explicit MouseButtonReleasedEvent(MouseCode button) : MouseButtonEvent(button) {}
		std::string toString() const override { return std::format("MouseButtonReleased: {}", m_button); }

		CATALYST_EVENT_CLASS_TYPE(MouseButtonReleased)
	};
}
