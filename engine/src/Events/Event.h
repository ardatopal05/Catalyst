#pragma once
#include "Core/Base.h"

#include <string>

namespace Catalyst {

	enum class EventType {
		None = 0,
		WindowClose, WindowResize, FramebufferResize, WindowFocus, WindowLostFocus, WindowMinimize,
		GraphicsDeviceRecreated,
		KeyPressed, KeyReleased, KeyTyped,
		MouseButtonPressed, MouseButtonReleased, MouseMoved, MouseScrolled
	};

	// Bir olay birden fazla kategoride olabilir (ör. MouseButtonPressed: Input | Mouse | MouseButton).
	enum EventCategory : unsigned int {
		EventCategoryNone        = 0,
		EventCategoryApplication = CATALYST_BIT(0),
		EventCategoryInput       = CATALYST_BIT(1),
		EventCategoryKeyboard    = CATALYST_BIT(2),
		EventCategoryMouse       = CATALYST_BIT(3),
		EventCategoryMouseButton = CATALYST_BIT(4),
	};

// Olay sınıflarındaki tekrar eden tanımlar.
#define CATALYST_EVENT_CLASS_TYPE(type) \
	static EventType getStaticType() { return EventType::type; } \
	EventType getEventType() const override { return getStaticType(); } \
	const char* getName() const override { return #type; }

#define CATALYST_EVENT_CLASS_CATEGORY(categories) \
	unsigned int getCategoryFlags() const override { return categories; }

	class CATALYST_API Event {
	public:
		virtual ~Event() = default;

		// Bir layer olayı işleyip "handled" yaparsa, olay alttaki layer'lara iletilmez.
		bool handled = false;

		virtual EventType getEventType() const = 0;
		virtual const char* getName() const = 0;
		virtual unsigned int getCategoryFlags() const = 0;
		virtual std::string toString() const { return getName(); }

		bool isInCategory(EventCategory category) const { return (getCategoryFlags() & category) != 0; }
	};

	class EventDispatcher {
	public:
		explicit EventDispatcher(Event& event) : m_event(event) {}

		// Olay T tipindeyse func(T&) çağrılır; func true dönerse olay "handled" olur.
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
}
