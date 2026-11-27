#pragma once
#include "Core/Base.h"
#include "Core/Time.h"
#include "Events/Event.h"

#include <cstdint>
#include <functional>
#include <string>

struct GLFWwindow;

namespace Catalyst {
	class GraphicsContext;

	enum class CursorMode {
		Normal,	// görünür, serbest
		Hidden,	// pencere üzerindeyken gizli, serbest
		Locked	// gizli ve pencereye kilitli; sınırsız hareket (FPS kamerası)
	};

	struct WindowSpecification {
		std::string title = "Catalyst";
		uint32_t width = 1280;
		uint32_t height = 720;
		bool vsync = true;
		bool fullscreen = false;
		bool resizable = true;
		// Başlıkta FPS / frame süresi / vsync durumu. Dist (dağıtılan oyun) dışında varsayılan olarak açık.
#ifdef CATALYST_DIST
		bool showFrameStats = false;
#else
		bool showFrameStats = true;
#endif
	};

	// Platform penceresi (GLFW). Grafik API'sini bilmez: API'ye özel her şeyi verilen GraphicsContext yapar.
	class CATALYST_API Window {
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		// context, pencereden uzun yaşamalıdır.
		Window(const WindowSpecification& specification, GraphicsContext& context);
		~Window();
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;

		// Pencere ve context başarıyla oluşturuldu mu?
		bool isValid() const { return m_window != nullptr && m_contextAttached; }

		void pollEvents();
		// Olay gelene kadar bekler (pencere küçültülmüşken CPU'yu boşa yakmamak için).
		void waitEvents();
		void swapBuffers();

		void setEventCallback(const EventCallbackFn& callback) { m_data.eventCallback = callback; }

		uint32_t getWidth() const { return m_data.width; }
		uint32_t getHeight() const { return m_data.height; }
		uint32_t getFramebufferWidth() const { return m_data.framebufferWidth; }
		uint32_t getFramebufferHeight() const { return m_data.framebufferHeight; }
		bool isMinimized() const { return m_data.minimized; }

		// Kullanıcının verdiği başlık. Ekranda görünen başlığa, açıksa frame istatistikleri eklenir;
		// setTitle istatistikleri silmez.
		const std::string& getTitle() const { return m_data.title; }
		void setTitle(const std::string& title);

		// Başlıkta frame istatistikleri gösterilsin mi?
		bool isShowingFrameStats() const { return m_showFrameStats; }
		void setShowFrameStats(bool show);
		// Application, Time yeni bir örnek ürettiğinde (yarım saniyede bir) çağırır.
		void setFrameStats(const FrameStats& stats);

		bool isVSync() const { return m_data.vsync; }
		void setVSync(bool enabled);

		bool isFullscreen() const { return m_data.fullscreen; }
		void setFullscreen(bool fullscreen);

		CursorMode getCursorMode() const { return m_cursorMode; }
		void setCursorMode(CursorMode mode);

		// İşletim sisteminin pencere tanıtıcısı (Windows: HWND). Vulkan/D3D12 swapchain'i bunu kullanır.
		void* getNativeHandle() const;
		// Platform katmanının iç detayı (GL context, ileride ImGui GLFW backend'i). Oyun kodu kullanmaz.
		GLFWwindow* getGLFWWindow() const { return m_window; }
	private:
		void installCallbacks();
		// Ekrandaki başlığı (kullanıcı başlığı + varsa istatistikler) yeniden oluşturur.
		void refreshTitle();

		GLFWwindow* m_window = nullptr;
		GraphicsContext& m_context;
		bool m_contextAttached = false;
		CursorMode m_cursorMode = CursorMode::Normal;

		bool m_showFrameStats = true;
		bool m_hasFrameStats = false;	// ilk örnek gelene kadar başlıkta istatistik yok
		FrameStats m_frameStats;

		// Tam ekrandan çıkınca geri dönülecek pencere konumu/boyutu.
		int m_windowedX = 0, m_windowedY = 0, m_windowedWidth = 0, m_windowedHeight = 0;

		// GLFW callback'lerinin eriştiği durum (glfwSetWindowUserPointer).
		struct WindowData {
			std::string title;
			uint32_t width = 0, height = 0;
			uint32_t framebufferWidth = 0, framebufferHeight = 0;
			bool vsync = true;
			bool fullscreen = false;
			bool minimized = false;
			EventCallbackFn eventCallback;
		};
		WindowData m_data;
	};
}
