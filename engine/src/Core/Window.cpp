#include "Core/Window.h"
#include "Core/Log/EngineLog.h"

// Platform penceresi grafik API başlıklarını çekmez (GL başlıkları yalnızca OpenGL backend'inde).
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

using namespace Catalyst;

Window::Window() : m_window(nullptr) {
	createWindow();
}

void Window::createWindow() {
	glfwSetErrorCallback([](int errorCode, const char* description) {
		CATALYST_CORE_ERROR("GLFW hatası ({0}): {1}", errorCode, description);
	});

	if (!glfwInit()) {
		CATALYST_CORE_CRITICAL("Failed to initialize GLFW");
		return;
	}
	// TODO(Faz 1.4): GL'e özel hint'ler OpenGL backend'inin "pencere oluşturmadan önce" kancasına taşınacak.
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	m_window = glfwCreateWindow(m_data.width, m_data.height, m_data.title, nullptr, nullptr);
	if (!m_window) {
		CATALYST_CORE_CRITICAL("Failed to create GLFW window (OpenGL 4.6 core destekleniyor mu?)");
		return;
	}

	glfwMakeContextCurrent(m_window);

	glfwSetWindowUserPointer(m_window, &m_data);

	// Event callback functions
	glfwSetWindowSizeCallback(m_window, [](GLFWwindow* window, int width, int height) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		data.width = width; data.height = height; WindowResizeEvent event(width, height); data.eventCallback(event);
	});

	glfwSetWindowCloseCallback(m_window, [](GLFWwindow* window) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		WindowCloseEvent event; data.eventCallback(event);
	});

	glfwSetKeyCallback(m_window, [](GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		switch (action) {
			case GLFW_PRESS: {
				KeyPressedEvent event(key, 0); data.eventCallback(event); break;
			}
			case GLFW_RELEASE: {
				KeyReleasedEvent event(key); data.eventCallback(event); break;
			}
			case GLFW_REPEAT: {
				KeyPressedEvent event(key, 1); data.eventCallback(event); break;
			}
		}
	});
	glfwSetCursorPosCallback(m_window, [](GLFWwindow* window, double xPos, double yPos) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		MouseMovedEvent event((float)xPos, (float)yPos); data.eventCallback(event);
	});
	glfwSetMouseButtonCallback(m_window, [](GLFWwindow* window, int button, int action, int /*mods*/) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		switch (action) {
		case GLFW_PRESS: {
			MouseButtonPressedEvent event(button); data.eventCallback(event); break;
		}
		case GLFW_RELEASE: {
			MouseButtonReleasedEvent event(button); data.eventCallback(event); break;
		}
		}
	});

	glfwSetScrollCallback(m_window, [](GLFWwindow* window, double xOffset, double yOffset) {
		WindowData& data = *(WindowData*)glfwGetWindowUserPointer(window);
		MouseScrolledEvent event((float)xOffset, (float)yOffset);
		data.eventCallback(event);
	});
}

GLFWwindow* Window::getWindowPointer() const {
	return m_window;
}

void Window::pollEvents() {
	glfwPollEvents();
}

Window::~Window() {
	if (m_window)
		glfwDestroyWindow(m_window);
	glfwTerminate();
}
