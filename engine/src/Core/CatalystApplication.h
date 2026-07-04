#pragma once
#include "../Renderer/Renderer.h"

namespace Catalyst {
	class CatalystApplication {
	public:
		CatalystApplication();
		void run();
		virtual void start() = 0;
		virtual void update() = 0;
	protected:
		Renderer& getRenderer() { return m_renderer; }
	private:
		Window m_window;
		Renderer m_renderer;
	};
}