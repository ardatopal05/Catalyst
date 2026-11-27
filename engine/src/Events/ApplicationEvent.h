#pragma once
#include "Events/Event.h"

#include <cstdint>
#include <format>

namespace Catalyst {

	class CATALYST_API WindowCloseEvent : public Event {
	public:
		CATALYST_EVENT_CLASS_TYPE(WindowClose)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

	// Pencerenin ekran koordinatlarındaki boyutu. Viewport için FramebufferResizeEvent kullanılmalı.
	class CATALYST_API WindowResizeEvent : public Event {
	public:
		WindowResizeEvent(uint32_t width, uint32_t height) : m_width(width), m_height(height) {}
		uint32_t getWidth() const { return m_width; }
		uint32_t getHeight() const { return m_height; }
		std::string toString() const override { return std::format("WindowResize: {}x{}", m_width, m_height); }

		CATALYST_EVENT_CLASS_TYPE(WindowResize)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		uint32_t m_width, m_height;
	};

	// Çizim yüzeyinin piksel boyutu. HiDPI ekranlarda pencere boyutundan farklı olabilir; viewport buna göre ayarlanır.
	// Pencere küçültüldüğünde 0x0 gelir.
	class CATALYST_API FramebufferResizeEvent : public Event {
	public:
		FramebufferResizeEvent(uint32_t width, uint32_t height) : m_width(width), m_height(height) {}
		uint32_t getWidth() const { return m_width; }
		uint32_t getHeight() const { return m_height; }
		std::string toString() const override { return std::format("FramebufferResize: {}x{}", m_width, m_height); }

		CATALYST_EVENT_CLASS_TYPE(FramebufferResize)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		uint32_t m_width, m_height;
	};

	class CATALYST_API WindowFocusEvent : public Event {
	public:
		CATALYST_EVENT_CLASS_TYPE(WindowFocus)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

	class CATALYST_API WindowLostFocusEvent : public Event {
	public:
		CATALYST_EVENT_CLASS_TYPE(WindowLostFocus)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	};

	// Pencere görev çubuğuna küçültüldü (minimized = true) ya da geri açıldı (false).
	class CATALYST_API WindowMinimizeEvent : public Event {
	public:
		explicit WindowMinimizeEvent(bool minimized) : m_minimized(minimized) {}
		bool isMinimized() const { return m_minimized; }
		std::string toString() const override { return std::format("WindowMinimize: {}", m_minimized); }

		CATALYST_EVENT_CLASS_TYPE(WindowMinimize)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		bool m_minimized;
	};
}
