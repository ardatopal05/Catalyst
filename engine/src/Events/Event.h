#pragma once
#include <functional>

namespace Catalyst {

	enum class EventType {
		None = 0,
		WindowClose, WindowResize, WindowFocus, WindowLostFocus,
		KeyPressed, KeyReleased, KeyTyped,
		MouseButtonPressed, MouseButtonReleased, MouseMoved, MouseScrolled
	};

	class Event {
	public:
		virtual ~Event() = default;
		bool handled = false;
		virtual EventType getEventType() const = 0;
		virtual const char* getName() const = 0;
	};

	class EventDispatcher {
	public:
		EventDispatcher(Event& event) : m_event(event) {};
		template<typename T, typename F>
		bool dispatch(const F& func) {
			if (m_event.getEventType() == T::getStaticType()) {
				m_event.handled |= func(static_cast<T&>(m_event));
				return true;
			}
			return false;
		}
	private:
		Event& m_event;
	};

	class WindowResizeEvent : public Event {
	public:
		WindowResizeEvent(int width, int height) : m_width(width), m_height(height) {}
		unsigned int getWidth() const { return m_width; }
		unsigned int getHeight() const { return m_height; }

		static EventType getStaticType() { return EventType::WindowResize; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "WindowResizeEvent"; }
	private:
		unsigned int m_width, m_height;
	};

	class WindowCloseEvent : public Event {
	public:
		WindowCloseEvent() = default;
		static EventType getStaticType() { return EventType::WindowClose; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "WindowCloseEvent"; }

	};

	class KeyPressedEvent : public Event {
	public:
		KeyPressedEvent(int keycode, int repeatCount) : m_repeatCount(repeatCount), m_keyCode(keycode) {}
		int getKeyCode() const { return m_keyCode; }
		int getRepeatCount() const { return m_repeatCount; }
		static EventType getStaticType() { return EventType::KeyPressed; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "KeyPressedEvent"; }
	private:
		int m_repeatCount, m_keyCode;
	};

	class MouseMovedEvent : public Event {
	public:
		MouseMovedEvent(float x, float y) : m_mouseX(x), m_mouseY(y) {}
		float getX() const { return m_mouseX; }
		float getY() const { return m_mouseY; }

		static EventType getStaticType() { return EventType::MouseMoved; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "MouseMovedEvent"; }
	private:
		float m_mouseX, m_mouseY;
	};

	class KeyReleasedEvent : public Event {
	public:
		KeyReleasedEvent(int keycode) : m_keyCode(keycode) {}
		int getKeyCode() const { return m_keyCode; }

		static EventType getStaticType() { return EventType::KeyReleased; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "KeyReleasedEvent"; }
	private:
		int m_keyCode;
	};

	class MouseButtonEvent : public Event {
	public:
		int getMouseButton() const { return m_button; }
	protected:
		MouseButtonEvent(int button) : m_button(button) {}
		int m_button;
	};

	class MouseButtonPressedEvent : public MouseButtonEvent {
	public:
		MouseButtonPressedEvent(int button) : MouseButtonEvent(button) {}
		static EventType getStaticType() { return EventType::MouseButtonPressed; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "MouseButtonPressedEvent"; }
	};

	class MouseButtonReleasedEvent : public MouseButtonEvent {
	public:
		MouseButtonReleasedEvent(int button) : MouseButtonEvent(button) {}
		static EventType getStaticType() { return EventType::MouseButtonReleased; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "MouseButtonReleasedEvent"; }
	};

	class MouseScrolledEvent : public Event {
	public:
		MouseScrolledEvent(float xOffset, float yOffset) : m_xOffset(xOffset), m_yOffset(yOffset) {}
		float getXOffset() const { return m_xOffset; }
		float getYOffset() const { return m_yOffset; }

		static EventType getStaticType() { return EventType::MouseScrolled; }
		virtual EventType getEventType() const override { return getStaticType(); }
		virtual const char* getName() const override { return "MouseScrolledEvent"; }
	private:
		float m_xOffset, m_yOffset;
	};
}