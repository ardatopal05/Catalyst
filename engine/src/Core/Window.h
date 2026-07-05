#pragma once
#include "../Events/Event.h"

struct GLFWwindow;
namespace Catalyst {
	class Window {
	public:
		using EventCallbackFn = std::function<void(Event&)>;

		Window();
		~Window();
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;
		GLFWwindow* getWindowPointer() const;
		void pollEvents();
		void setEventCallback(const EventCallbackFn& callback) { m_data.eventCallback = callback; }
	private:
		void createWindow();
		GLFWwindow* m_window;
		struct WindowData {
			int width = 800, height = 800;
			const char* title = "Catalyst";
			EventCallbackFn eventCallback;
		};
		WindowData m_data;
	};
}