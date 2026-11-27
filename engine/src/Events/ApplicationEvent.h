#pragma once
#include "Events/Event.h"
#include "RHI/GraphicsAPI.h"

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

	// Grafik cihazı yeniden oluşturuldu (grafik API'si değişti ya da cihaz kaybından kurtulundu).
	// Bütün RHI handle'ları geçerli kalır; RecreatePolicy::OwnerReuploads buffer'ların sahipleri
	// verilerini bu olayda yeniden yazmalıdır. Render target içerikleri kaybolmuştur.
	class CATALYST_API GraphicsDeviceRecreatedEvent : public Event {
	public:
		GraphicsDeviceRecreatedEvent(GraphicsAPI previousAPI, GraphicsAPI newAPI) : m_previousAPI(previousAPI), m_newAPI(newAPI) {}
		GraphicsAPI getPreviousAPI() const { return m_previousAPI; }
		GraphicsAPI getNewAPI() const { return m_newAPI; }
		std::string toString() const override { return std::format("GraphicsDeviceRecreated: {} -> {}", Catalyst::toString(m_previousAPI), Catalyst::toString(m_newAPI)); }

		CATALYST_EVENT_CLASS_TYPE(GraphicsDeviceRecreated)
		CATALYST_EVENT_CLASS_CATEGORY(EventCategoryApplication)
	private:
		GraphicsAPI m_previousAPI, m_newAPI;
	};
}
