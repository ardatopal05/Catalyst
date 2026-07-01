#include "pch.h"
#include "include/Window.h"

using namespace Catalyst;
Window::Window() : m_window(nullptr) {
	createWindow();
}

void Window::createWindow() {
	if (!glfwInit()) {
		std::cout << "Failed to initialize GLFW";
		return;
	}
	m_window = glfwCreateWindow(m_data->width, m_data->height, m_data->title, nullptr, nullptr);
	if (!m_window) {
		glfwTerminate();
		return;
	}
	glfwMakeContextCurrent(m_window);
}

GLFWwindow* Window::getWindowPointer() {
	return m_window;
}

Window::~Window() {
	glfwTerminate();
}