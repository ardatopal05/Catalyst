#include "src/Core/CatalystApplication.h"

using namespace Catalyst;

CatalystApplication* CatalystApplication::s_instance = nullptr;
CatalystApplication::CatalystApplication() : m_renderer(Renderer(Renderer::API::OpenGL)) {
	s_instance = this;
	m_window.setEventCallback([this](Event& e) { onEvent(e); });
}

void CatalystApplication::close() {
	m_running = false;
}

void CatalystApplication::onEvent(Event& e) {
	EventDispatcher dispatcher(e);
	dispatcher.dispatch<WindowCloseEvent>([this](WindowCloseEvent& e) { return onWindowClose(e); });
	dispatcher.dispatch<WindowResizeEvent>([this](WindowResizeEvent& e) { return onWindowResize(e); });
}

bool CatalystApplication::onWindowClose(WindowCloseEvent& e) {
	m_running = false;	//pencere kapatýldý
	return true;		//event yakalandý
}

bool CatalystApplication::onWindowResize(WindowResizeEvent& e) {
	if (e.getWidth() == 0 || e.getHeight() == 0)
		return false;
	m_renderer.onWindowResize(e.getWidth(), e.getHeight());
	return false;
}

void CatalystApplication::run() {
	start();
	while (m_running) {
		m_window.pollEvents();
		update();
		m_renderer.swapBuffers(m_window);
	}
}

CatalystApplication::~CatalystApplication() {}