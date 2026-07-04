#include "src/Core/CatalystApplication.h"

using namespace Catalyst;

CatalystApplication::CatalystApplication() : m_renderer(Renderer(Renderer::API::OpenGL)) {}

void CatalystApplication::run() {
	start();
	while (m_window.checkIfWindowIsOpen()) {
		m_window.pollEvents();
		update();
		m_renderer.swapBuffers(m_window);
	}
}