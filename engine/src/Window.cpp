#include "GLFW/glfw3.h"
#include <iostream>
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
	glfwTerminate();
}