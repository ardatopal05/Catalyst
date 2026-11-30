#include "Platform/Window.h"
#include "Core/Assert.h"
#include "Core/Input/InputState.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

// Platform penceresi grafik API başlıklarını çekmez (GL başlıkları yalnızca OpenGL backend'inde).
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <format>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#define GLFW_EXPOSE_NATIVE_WIN32
	#include <GLFW/glfw3native.h>
#endif

using namespace Catalyst;

namespace {
	// GLFW süreç başına bir kez başlatılır; birden fazla pencere olursa son pencere kapanınca sonlandırılır.
	uint32_t s_glfwWindowCount = 0;

	void onGLFWError(int errorCode, const char* description) {
		CATALYST_CORE_ERROR("GLFW hatası ({0}): {1}", errorCode, description);
	}
}

Window::Window(const WindowSpecification& specification, const std::function<void()>& applyGraphicsHints) {
	CATALYST_PROFILE_FUNCTION();
	m_data.title = specification.title;
	m_showFrameStats = specification.showFrameStats;

	if (s_glfwWindowCount == 0) {
		glfwSetErrorCallback(onGLFWError);
		if (!glfwInit()) {
			CATALYST_CORE_CRITICAL("Failed to initialize GLFW");
			return;
		}
	}

	// API'ye özel hint'ler (GL sürümü/profili ya da Vulkan/D3D12 için GLFW_NO_API) RHI'nin işi.
	glfwDefaultWindowHints();
	if (applyGraphicsHints)
		applyGraphicsHints();
	else
		glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, specification.resizable ? GLFW_TRUE : GLFW_FALSE);

	m_windowedWidth = static_cast<int>(specification.width);
	m_windowedHeight = static_cast<int>(specification.height);
	if (specification.x && specification.y) {
		m_windowedX = *specification.x;
		m_windowedY = *specification.y;
		// Pencere doğrudan istenen konumda açılır (önce açılıp sonra taşınmaz: titreme olmaz).
		glfwWindowHint(GLFW_POSITION_X, m_windowedX);
		glfwWindowHint(GLFW_POSITION_Y, m_windowedY);
	}

	GLFWmonitor* monitor = nullptr;
	int width = static_cast<int>(specification.width);
	int height = static_cast<int>(specification.height);
	if (specification.fullscreen) {
		monitor = glfwGetPrimaryMonitor();
		const GLFWvidmode* mode = glfwGetVideoMode(monitor);
		width = mode->width;
		height = mode->height;
	}

	m_window = glfwCreateWindow(width, height, m_data.title.c_str(), monitor, nullptr);
	if (!m_window) {
		CATALYST_CORE_CRITICAL("Failed to create window '{0}' ({1}x{2})", m_data.title, width, height);
		if (s_glfwWindowCount == 0)
			glfwTerminate();
		return;
	}
	++s_glfwWindowCount;
	m_data.fullscreen = specification.fullscreen;

	int actualWidth = 0, actualHeight = 0, fbWidth = 0, fbHeight = 0;
	glfwGetWindowSize(m_window, &actualWidth, &actualHeight);
	glfwGetFramebufferSize(m_window, &fbWidth, &fbHeight);
	m_data.width = static_cast<uint32_t>(actualWidth);
	m_data.height = static_cast<uint32_t>(actualHeight);
	m_data.framebufferWidth = static_cast<uint32_t>(fbWidth);
	m_data.framebufferHeight = static_cast<uint32_t>(fbHeight);

	installCallbacks();
	if (specification.cursorMode != CursorMode::Normal)
		setCursorMode(specification.cursorMode);
	CATALYST_CORE_INFO("Window '{0}' oluşturuldu: {1}x{2} (framebuffer {3}x{4})",
		m_data.title, m_data.width, m_data.height, m_data.framebufferWidth, m_data.framebufferHeight);
}

WindowSpecification Window::captureSpecification() const {
	WindowSpecification specification;
	specification.title = m_data.title;
	specification.fullscreen = m_data.fullscreen;
	specification.showFrameStats = m_showFrameStats;
	specification.cursorMode = m_cursorMode;

	int x = m_windowedX, y = m_windowedY, width = m_windowedWidth, height = m_windowedHeight;
	if (m_window && !m_data.fullscreen && !m_data.minimized) {
		glfwGetWindowPos(m_window, &x, &y);
		glfwGetWindowSize(m_window, &width, &height);
	}
	specification.x = x;
	specification.y = y;
	specification.width = static_cast<uint32_t>(width);
	specification.height = static_cast<uint32_t>(height);
	return specification;
}

Window::~Window() {
	for (GLFWcursor*& cursor : m_cursors) {
		if (cursor)
			glfwDestroyCursor(cursor);
		cursor = nullptr;
	}
	if (m_window) {
		glfwDestroyWindow(m_window);
		m_window = nullptr;
		if (--s_glfwWindowCount == 0)
			glfwTerminate();
	}
}

void Window::installCallbacks() {
	// Callback'ler pencerenin durumuna (WindowData) user pointer üzerinden erişir. Callback'ler, olay callback'i
	// henüz atanmamışsa (d.eventCallback boş) olayı sessizce atlar.
	glfwSetWindowUserPointer(m_window, &m_data);

	glfwSetWindowSizeCallback(m_window, [](GLFWwindow* window, int width, int height) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		d.width = static_cast<uint32_t>(width);
		d.height = static_cast<uint32_t>(height);
		if (d.eventCallback) { WindowResizeEvent e(d.width, d.height); d.eventCallback(e); }
	});

	glfwSetFramebufferSizeCallback(m_window, [](GLFWwindow* window, int width, int height) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		d.framebufferWidth = static_cast<uint32_t>(width);
		d.framebufferHeight = static_cast<uint32_t>(height);
		if (d.eventCallback) { FramebufferResizeEvent e(d.framebufferWidth, d.framebufferHeight); d.eventCallback(e); }
	});

	glfwSetWindowIconifyCallback(m_window, [](GLFWwindow* window, int iconified) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		d.minimized = iconified == GLFW_TRUE;
		if (d.eventCallback) { WindowMinimizeEvent e(d.minimized); d.eventCallback(e); }
	});

	glfwSetWindowFocusCallback(m_window, [](GLFWwindow* window, int focused) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (!d.eventCallback) return;
		if (focused == GLFW_TRUE) { WindowFocusEvent e; d.eventCallback(e); }
		else { WindowLostFocusEvent e; d.eventCallback(e); }
	});

	glfwSetWindowCloseCallback(m_window, [](GLFWwindow* window) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (d.eventCallback) { WindowCloseEvent e; d.eventCallback(e); }
	});

	glfwSetKeyCallback(m_window, [](GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		// GLFW_KEY_UNKNOWN (-1): klavye düzenine özel, kodu olmayan tuşlar.
		if (!d.eventCallback || key < 0 || key > static_cast<int>(Key::Last))
			return;
		const KeyCode keyCode = static_cast<KeyCode>(key);
		switch (action) {
		case GLFW_PRESS:   { KeyPressedEvent e(keyCode, false); d.eventCallback(e); break; }
		case GLFW_REPEAT:  { KeyPressedEvent e(keyCode, true); d.eventCallback(e); break; }
		case GLFW_RELEASE: { KeyReleasedEvent e(keyCode); d.eventCallback(e); break; }
		default: break;
		}
	});

	glfwSetCharCallback(m_window, [](GLFWwindow* window, unsigned int codepoint) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (d.eventCallback) { KeyTypedEvent e(codepoint); d.eventCallback(e); }
	});

	glfwSetMouseButtonCallback(m_window, [](GLFWwindow* window, int button, int action, int /*mods*/) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (!d.eventCallback || button < 0 || button > static_cast<int>(Mouse::ButtonLast))
			return;
		const MouseCode code = static_cast<MouseCode>(button);
		switch (action) {
		case GLFW_PRESS:   { MouseButtonPressedEvent e(code); d.eventCallback(e); break; }
		case GLFW_RELEASE: { MouseButtonReleasedEvent e(code); d.eventCallback(e); break; }
		default: break;
		}
	});

	glfwSetCursorPosCallback(m_window, [](GLFWwindow* window, double x, double y) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (d.eventCallback) { MouseMovedEvent e(static_cast<float>(x), static_cast<float>(y)); d.eventCallback(e); }
	});

	glfwSetScrollCallback(m_window, [](GLFWwindow* window, double xOffset, double yOffset) {
		auto& d = *static_cast<WindowData*>(glfwGetWindowUserPointer(window));
		if (d.eventCallback) { MouseScrolledEvent e(static_cast<float>(xOffset), static_cast<float>(yOffset)); d.eventCallback(e); }
	});
}

void Window::pollEvents() {
	CATALYST_PROFILE_FUNCTION();
	glfwPollEvents();
}

void Window::waitEvents() {
	glfwWaitEvents();
}

void Window::setTitle(const std::string& title) {
	m_data.title = title;
	refreshTitle();
}

void Window::pollGamepads(InputState& input) const {
	// GLFW'nin gamepad eşlemesi (SDL_GameControllerDB) olan cihazlar: Xbox, PlayStation, Switch Pro vb. aynı düzende.
	for (int index = 0; index < InputState::MaxGamepads; ++index) {
		if (input.isGamepadSimulated(index))
			continue;
		const int joystick = GLFW_JOYSTICK_1 + index;
		GLFWgamepadstate state;
		if (!glfwJoystickIsGamepad(joystick) || !glfwGetGamepadState(joystick, &state)) {
			input.setGamepad(index, false);
			continue;
		}
		InputState::GamepadButtons buttons{};
		for (size_t button = 0; button < buttons.size(); ++button)
			buttons[button] = state.buttons[button] == GLFW_PRESS;
		InputState::GamepadAxes axes{};
		axes[GamepadAxis::LeftX] = state.axes[GLFW_GAMEPAD_AXIS_LEFT_X];
		axes[GamepadAxis::LeftY] = -state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];	// GLFW'de aşağı pozitif; bizde yukarı
		axes[GamepadAxis::RightX] = state.axes[GLFW_GAMEPAD_AXIS_RIGHT_X];
		axes[GamepadAxis::RightY] = -state.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y];
		axes[GamepadAxis::LeftTrigger] = (state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] + 1.0f) * 0.5f;	// -1..1 -> 0..1
		axes[GamepadAxis::RightTrigger] = (state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] + 1.0f) * 0.5f;
		input.setGamepad(index, true, buttons, axes);
	}
}

void Window::focus() {
	if (!m_window)
		return;
	if (glfwGetWindowAttrib(m_window, GLFW_ICONIFIED))
		glfwRestoreWindow(m_window);
	glfwShowWindow(m_window);
	glfwFocusWindow(m_window);
}

void Window::setShowFrameStats(bool show) {
	m_showFrameStats = show;
	refreshTitle();
}

void Window::setFrameStats(const FrameStats& stats) {
	m_frameStats = stats;
	m_hasFrameStats = true;
	// Gizliyken başlığa dokunma (glfwSetWindowTitle bir işletim sistemi çağrısı).
	if (m_showFrameStats)
		refreshTitle();
}

void Window::refreshTitle() {
	if (!m_window)
		return;
	if (!m_showFrameStats || !m_hasFrameStats) {
		glfwSetWindowTitle(m_window, m_data.title.c_str());
		return;
	}
	// Örn: "Catalyst Sandbox | 288 FPS | 3.47 ms (max 5.12) | OpenGL | VSync açık"
	const std::string title = std::format("{} | {:.0f} FPS | {:.2f} ms (max {:.2f}) | {} | VSync {}",
		m_data.title, m_frameStats.fps, m_frameStats.averageFrameTimeMs, m_frameStats.maxFrameTimeMs,
		m_graphicsAPIName, m_vsync ? "açık" : "kapalı");
	glfwSetWindowTitle(m_window, title.c_str());
}

void Window::setGraphicsInfo(const std::string& apiName, bool vsync) {
	if (apiName == m_graphicsAPIName && vsync == m_vsync)
		return;
	m_graphicsAPIName = apiName;
	m_vsync = vsync;
	if (m_showFrameStats)
		refreshTitle();
}

void Window::setFullscreen(bool fullscreen) {
	if (fullscreen == m_data.fullscreen || !m_window)
		return;

	if (fullscreen) {
		glfwGetWindowPos(m_window, &m_windowedX, &m_windowedY);
		glfwGetWindowSize(m_window, &m_windowedWidth, &m_windowedHeight);
		GLFWmonitor* monitor = glfwGetPrimaryMonitor();
		const GLFWvidmode* mode = glfwGetVideoMode(monitor);
		glfwSetWindowMonitor(m_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
	}
	else {
		glfwSetWindowMonitor(m_window, nullptr, m_windowedX, m_windowedY, m_windowedWidth, m_windowedHeight, GLFW_DONT_CARE);
	}
	m_data.fullscreen = fullscreen;
	// Not: monitör değişince bazı sürücüler swap interval'ı sıfırlar; Application framebuffer boyutu
	// değiştiğinde vsync'i yeniden uygular.
}

void Window::setCursorMode(CursorMode mode) {
	m_cursorMode = mode;
	switch (mode) {
	case CursorMode::Normal:
		glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
		break;
	case CursorMode::Hidden:
		glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
		break;
	case CursorMode::Locked:
		glfwSetInputMode(m_window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
		break;
	}
	// Kilitliyken ham fare hareketi (işletim sisteminin ivmelendirmesi olmadan) kamera için daha iyi.
	if (glfwRawMouseMotionSupported())
		glfwSetInputMode(m_window, GLFW_RAW_MOUSE_MOTION, mode == CursorMode::Locked ? GLFW_TRUE : GLFW_FALSE);
}

void Window::setCursorShape(CursorShape shape) {
	if (!m_window || shape == m_cursorShape || shape == CursorShape::Count)
		return;
	m_cursorShape = shape;
	if (shape == CursorShape::Arrow) {
		glfwSetCursor(m_window, nullptr);	// varsayılan ok
		return;
	}
	GLFWcursor*& cursor = m_cursors[static_cast<size_t>(shape)];
	if (!cursor) {
		int glfwShape = GLFW_ARROW_CURSOR;
		switch (shape) {
		case CursorShape::TextInput:  glfwShape = GLFW_IBEAM_CURSOR; break;
		case CursorShape::ResizeAll:  glfwShape = GLFW_RESIZE_ALL_CURSOR; break;
		case CursorShape::ResizeNS:   glfwShape = GLFW_RESIZE_NS_CURSOR; break;
		case CursorShape::ResizeEW:   glfwShape = GLFW_RESIZE_EW_CURSOR; break;
		case CursorShape::ResizeNESW: glfwShape = GLFW_RESIZE_NESW_CURSOR; break;
		case CursorShape::ResizeNWSE: glfwShape = GLFW_RESIZE_NWSE_CURSOR; break;
		case CursorShape::Hand:       glfwShape = GLFW_POINTING_HAND_CURSOR; break;
		case CursorShape::NotAllowed: glfwShape = GLFW_NOT_ALLOWED_CURSOR; break;
		default: break;
		}
		cursor = glfwCreateStandardCursor(glfwShape);
	}
	glfwSetCursor(m_window, cursor);
}

std::string Window::getClipboardText() const {
	const char* text = m_window ? glfwGetClipboardString(m_window) : nullptr;
	return text ? std::string(text) : std::string();
}

void Window::setClipboardText(const std::string& text) {
	if (m_window)
		glfwSetClipboardString(m_window, text.c_str());
}

void* Window::getNativeHandle() const {
#ifdef _WIN32
	return m_window ? static_cast<void*>(glfwGetWin32Window(m_window)) : nullptr;
#else
	return nullptr;
#endif
}
