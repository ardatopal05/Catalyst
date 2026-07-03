#pragma once

struct GLFWwindow;
namespace Catalyst {
	class Window {
	public:
		Window();
		~Window();
		GLFWwindow* getWindowPointer();
		void pollEvents();
		bool checkIfWindowIsOpen();
	private:
		void createWindow();
		GLFWwindow* m_window;
		struct WindowData {
			int width = 800, height = 800;
			const char* title = "Catalyst";
		};
		WindowData m_data;
	};
}