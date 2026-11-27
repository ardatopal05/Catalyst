#include "Core/CatalystApplication.h"

using namespace Catalyst;

CatalystApplication* CatalystApplication::s_instance = nullptr;

CatalystApplication::CatalystApplication() : m_renderer(Renderer::API::OpenGL) {
	s_instance = this;
	m_window.setEventCallback([this](Event& e) { onEvent(e); });
	// Motor içi başlatma kullanıcı koduna bırakılmaz: pencere/context hazır olduğu anda renderer başlatılır.
	m_renderer.init();
}

void CatalystApplication::close() {
	m_running = false;
}

void CatalystApplication::onEvent(Event& e) {
	EventDispatcher dispatcher(e);
	dispatcher.dispatch<WindowCloseEvent>([this](WindowCloseEvent& e) { return onWindowClose(e); });
	dispatcher.dispatch<WindowResizeEvent>([this](WindowResizeEvent& e) { return onWindowResize(e); });
}

bool CatalystApplication::onWindowClose(WindowCloseEvent&) {
	m_running = false;	// pencere kapatıldı
	return true;		// event yakalandı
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
