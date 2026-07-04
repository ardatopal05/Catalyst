#include "GLFW/glfw3.h"
#include <iostream>
#include "src/Core/CatalystApplication.h"

using namespace Catalyst;
Window::Window() : m_window(nullptr) {
	createWindow();
}

void Window::createWindow() {
	if (!glfwInit()) {
		std::cout << "Failed to initialize GLFW";
		return;
	}

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

	m_window = glfwCreateWindow(m_data.width, m_data.height, m_data.title, 0, 0);
	if (!m_window) {
		glfwTerminate();
		return;
	}

	glfwMakeContextCurrent(m_window);
}

bool Window::checkIfWindowIsOpen() {
	if (!glfwWindowShouldClose(m_window))
		return true;
	else
		return false;
}

GLFWwindow* Window::getWindowPointer() {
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