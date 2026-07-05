#pragma once
#include "../Renderer/Renderer.h"
#include "../Events/Event.h"

namespace Catalyst {
	class CatalystApplication {
	public:
		CatalystApplication();
		virtual ~CatalystApplication();
		void run();
		virtual void start() = 0;
		virtual void update() = 0;
		virtual void onEvent(Event& e);
		void close();
		inline static CatalystApplication& get() { return *s_instance; }
		inline const Window& getWindow() const { return m_window; }
	protected:
		Renderer& getRenderer() { return m_renderer; }
	private:
		Window m_window;
		Renderer m_renderer;
		bool onWindowClose(WindowCloseEvent& e);
		bool onWindowResize(WindowResizeEvent& e);
		bool m_running = true;
		static CatalystApplication* s_instance;
	};
}