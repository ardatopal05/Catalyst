#pragma once
#include "Core/Base.h"
#include "Core/Time.h"
#include "Events/Event.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

struct GLFWwindow;
struct GLFWcursor;

namespace Catalyst {
	class InputState;

	enum class CursorMode {
		Normal,	// görünür, serbest
		Hidden,	// pencere üzerindeyken gizli, serbest
		Locked	// gizli ve pencereye kilitli; sınırsız hareket (FPS kamerası)
	};

	// İşletim sisteminin standart imleç şekilleri (ImGui ve editör kullanır).
	enum class CursorShape : uint8_t {
		Arrow, TextInput, ResizeAll, ResizeNS, ResizeEW, ResizeNESW, ResizeNWSE, Hand, NotAllowed,
		Count
	};

	struct WindowSpecification {
		std::string title = "Catalyst";
		uint32_t width = 1280;		// pencere modundaki boyut (tam ekrandayken de geri dönülecek boyut)
		uint32_t height = 720;
		std::optional<int> x, y;	// pencere modundaki konum; boşsa işletim sistemi seçer
		bool fullscreen = false;
		bool resizable = true;
		// Başlıkta FPS / frame süresi / grafik API'si / vsync. Dist (dağıtılan oyun) dışında varsayılan olarak açık.
#ifdef CATALYST_DIST
		bool showFrameStats = false;
#else
		bool showFrameStats = true;
#endif
		CursorMode cursorMode = CursorMode::Normal;
	};

	// Platform penceresi (GLFW). Grafik API'sini bilmez: API'ye özel pencere ayarlarını (ör. OpenGL sürümü)
	// oluşturucuya verilen kanca uygular; context/swapchain'i RHI kurar (RHI::Device).
	class CATALYST_API Window {
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		// applyGraphicsHints: pencere oluşturulmadan hemen önce çağrılır (bkz. RHI::Device::applyWindowHints).
		Window(const WindowSpecification& specification, const std::function<void()>& applyGraphicsHints = {});
		~Window();
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;

		bool isValid() const { return m_window != nullptr; }

		void pollEvents();
		// Olay gelene kadar bekler (pencere küçültülmüşken CPU'yu boşa yakmamak için).
		void waitEvents();

		void setEventCallback(const EventCallbackFn& callback) { m_data.eventCallback = callback; }

		uint32_t getWidth() const { return m_data.width; }
		uint32_t getHeight() const { return m_data.height; }
		uint32_t getFramebufferWidth() const { return m_data.framebufferWidth; }
		uint32_t getFramebufferHeight() const { return m_data.framebufferHeight; }
		bool isMinimized() const { return m_data.minimized; }

		// Pencerenin şu anki durumu, aynısını yeniden oluşturmak için (grafik API değişiminde pencere yeniden açılır).
		WindowSpecification captureSpecification() const;

		// Kullanıcının verdiği başlık. Ekranda görünen başlığa, açıksa frame istatistikleri eklenir;
		// setTitle istatistikleri silmez.
		const std::string& getTitle() const { return m_data.title; }
		void setTitle(const std::string& title);

		// Bağlı gamepad'leri yoklar ve input'a yazar (her frame, olaylardan sonra).
		void pollGamepads(InputState& input) const;

		// Pencereyi öne getirir (simge durumundaysa açar). Windows yalnızca öndeki sürecin izin verdiği pencereyi öne alır
		// (ör. Visual Studio'nun başlattığı süreç AllowSetForegroundWindow ile izin verir); yoksa görev çubuğunda yanıp söner.
		void focus();

		// Başlıkta frame istatistikleri gösterilsin mi?
		bool isShowingFrameStats() const { return m_showFrameStats; }
		void setShowFrameStats(bool show);
		// Application çağırır: istatistikler yarım saniyede bir, grafik bilgisi değiştikçe.
		void setFrameStats(const FrameStats& stats);
		void setGraphicsInfo(const std::string& apiName, bool vsync);

		bool isFullscreen() const { return m_data.fullscreen; }
		void setFullscreen(bool fullscreen);

		CursorMode getCursorMode() const { return m_cursorMode; }
		void setCursorMode(CursorMode mode);
		void setCursorShape(CursorShape shape);

		// Pano (UTF-8).
		std::string getClipboardText() const;
		void setClipboardText(const std::string& text);

		// İşletim sisteminin pencere tanıtıcısı (Windows: HWND). Vulkan/D3D12 swapchain'i bunu kullanır.
		void* getNativeHandle() const;
		// Platform katmanının iç detayı (GL context, ileride ImGui GLFW backend'i). Oyun kodu kullanmaz.
		GLFWwindow* getGLFWWindow() const { return m_window; }
	private:
		void installCallbacks();
		// Ekrandaki başlığı (kullanıcı başlığı + varsa istatistikler) yeniden oluşturur.
		void refreshTitle();

		GLFWwindow* m_window = nullptr;
		CursorMode m_cursorMode = CursorMode::Normal;
		CursorShape m_cursorShape = CursorShape::Arrow;
		std::array<GLFWcursor*, static_cast<size_t>(CursorShape::Count)> m_cursors{};	// ilk kullanımda oluşturulur

		bool m_showFrameStats = true;
		bool m_hasFrameStats = false;	// ilk örnek gelene kadar başlıkta istatistik yok
		FrameStats m_frameStats;
		std::string m_graphicsAPIName;
		bool m_vsync = false;

		// Tam ekrandan çıkınca geri dönülecek pencere konumu/boyutu.
		int m_windowedX = 100, m_windowedY = 100, m_windowedWidth = 0, m_windowedHeight = 0;

		// GLFW callback'lerinin eriştiği durum (glfwSetWindowUserPointer).
		struct WindowData {
			std::string title;
			uint32_t width = 0, height = 0;
			uint32_t framebufferWidth = 0, framebufferHeight = 0;
			bool fullscreen = false;
			bool minimized = false;
			EventCallbackFn eventCallback;
		};
		WindowData m_data;
	};
}
