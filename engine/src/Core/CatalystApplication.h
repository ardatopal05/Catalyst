#pragma once
#include "Core/Window.h"
#include "Events/Event.h"
#include "Renderer/Renderer.h"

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
		bool onWindowClose(WindowCloseEvent& e);
		bool onWindowResize(WindowResizeEvent& e);

		// Üye sırası önemli: pencere (ve GL context'i) renderer'dan önce oluşturulur, sonra yok edilir.
		// Faz 1'de bu örtük sıra, açık bir init/shutdown sırasıyla değiştirilecek.
		Window m_window;
		Renderer m_renderer;
		bool m_running = true;
		static CatalystApplication* s_instance;
	};
}
