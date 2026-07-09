#include "GLFW/glfw3.h"
#include <iostream>
#include "src/Core/CatalystApplication.h"
#include "Log/EngineLog.h"

using namespace Catalyst;
Window::Window() : m_window(nullptr) {
	createWindow();
}

void Window::createWindow() {
	if (!glfwInit()) {
		CATALYST_CORE_CRITICAL("Failed to initialize GLFW");
		return;
	}
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	m_window = glfwCreateWindow(m_data.width, m_data.height, m_data.title, nullptr, nullptr);
	if (!m_window) {
		glfwTerminate();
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
	
	glfwSetKeyCallback(m_window, [](GLFWwindow* window, int key, int scancode, int action, int mods) {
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
	glfwSetMouseButtonCallback(m_window, [](GLFWwindow* window, int button, int action, int mods) {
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