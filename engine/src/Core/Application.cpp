#include "Core/Application.h"
#include "Core/Assert.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Input/Input.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Core/Time.h"
#include "Events/ApplicationEvent.h"
#include "Platform/Window.h"
#include "Renderer/GraphicsContext.h"
#include "Renderer/Renderer.h"

#if defined(CATALYST_DEBUG) && defined(_MSC_VER)
	#include <crtdbg.h>
#endif

using namespace Catalyst;

Application* Application::s_instance = nullptr;

Application::Application(const ApplicationSpecification& specification) : m_specification(specification) {
	CATALYST_PROFILE_FUNCTION();
#if defined(CATALYST_DEBUG) && defined(_MSC_VER)
	// Debug'da süreç kapanırken CRT bellek sızıntısı raporu (debugger Output penceresi + stderr).
	_CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
	_CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG | _CRTDBG_MODE_FILE);
	_CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
#endif

	if (s_instance) {
		// Log henüz başlatılmamış olabilir; yine de dene.
		CATALYST_CORE_CRITICAL("Aynı anda yalnızca bir Application olabilir.");
		return;
	}
	s_instance = this;
	m_running = init();
}

Application::~Application() {
	shutdown();
}

Application& Application::get() {
	CATALYST_CORE_ASSERT(s_instance, "Application henüz oluşturulmadı.");
	return *s_instance;
}

bool Application::init() {
	CATALYST_PROFILE_FUNCTION();

	// 1) Çalışma dizini (log dosyası ve project:// buna göre çözülür)
	std::error_code workingDirectoryError;
	if (!m_specification.workingDirectory.empty())
		std::filesystem::current_path(m_specification.workingDirectory, workingDirectoryError);

	// 2) Log
	Log::init(m_specification.logFile);
	if (workingDirectoryError)
		CATALYST_CORE_WARN("Çalışma dizini '{0}' yapılamadı: {1}", m_specification.workingDirectory.string(), workingDirectoryError.message());
	CATALYST_CORE_INFO("'{0}' başlatılıyor (grafik API: {1})", m_specification.name, toString(m_specification.graphicsAPI));

	// 3) Sanal dosya sistemi
	FileSystem::init();

	// 4) Pencere + grafik context'i
	m_graphicsContext = GraphicsContext::create(m_specification.graphicsAPI);
	if (!m_graphicsContext)
		return false;

	WindowSpecification windowSpecification;
	windowSpecification.title = m_specification.name;
	windowSpecification.width = m_specification.windowWidth;
	windowSpecification.height = m_specification.windowHeight;
	windowSpecification.vsync = m_specification.vsync;
	windowSpecification.fullscreen = m_specification.fullscreen;
	windowSpecification.showFrameStats = m_specification.showFrameStats;
	m_window = std::make_unique<Window>(windowSpecification, *m_graphicsContext);
	if (!m_window->isValid()) {
		CATALYST_CORE_CRITICAL("Pencere oluşturulamadı; uygulama başlatılamıyor.");
		return false;
	}
	m_window->setEventCallback([this](Event& event) { onEvent(event); });

	// 5) Renderer (Faz 2'de: RHI device + renderer)
	m_renderer = std::make_unique<Renderer>(m_specification.graphicsAPI);
	if (!m_renderer->init())
		return false;
	m_renderer->onFramebufferResize(m_window->getFramebufferWidth(), m_window->getFramebufferHeight());

	// 6) ImGui (Faz 3)

	Time::reset();
	return true;
}

void Application::shutdown() {
	if (m_shutDown)
		return;
	m_shutDown = true;
	m_running = false;

	if (s_instance == this) {
		CATALYST_PROFILE_SCOPE("Application::shutdown");
		CATALYST_CORE_INFO("'{0}' kapatılıyor", m_specification.name);

		// Ters sırada: Layer'lar (en üstten) -> Renderer -> Window/context -> FileSystem -> Log.
		// GPU kaynakları, sahibi olan context (pencere) yok edilmeden önce serbest bırakılır.
		while (!m_layerStack.empty()) {
			std::unique_ptr<Layer> layer = m_layerStack.popTop();
			layer->onDetach();
		}
		if (m_renderer) {
			m_renderer->shutdown();
			m_renderer.reset();
		}
		m_window.reset();
		m_graphicsContext.reset();
		FileSystem::shutdown();
		Log::shutdown();

		s_instance = nullptr;
	}
}

void Application::close() {
	m_running = false;
}

Layer* Application::pushLayer(std::unique_ptr<Layer> layer) {
	Layer* raw = m_layerStack.pushLayer(std::move(layer));
	raw->onAttach();
	return raw;
}

Layer* Application::pushOverlay(std::unique_ptr<Layer> overlay) {
	Layer* raw = m_layerStack.pushOverlay(std::move(overlay));
	raw->onAttach();
	return raw;
}

std::unique_ptr<Layer> Application::popLayer(Layer* layer) {
	std::unique_ptr<Layer> owned = m_layerStack.popLayer(layer);
	if (owned)
		owned->onDetach();
	return owned;
}

std::unique_ptr<Layer> Application::popOverlay(Layer* overlay) {
	std::unique_ptr<Layer> owned = m_layerStack.popOverlay(overlay);
	if (owned)
		owned->onDetach();
	return owned;
}

void Application::run() {
	if (!m_running) {
		CATALYST_CORE_ERROR("Application::run: uygulama başlatılamadığı için döngü çalıştırılmıyor.");
		return;
	}

	while (m_running) {
		// 1) Zaman (yarım saniyede bir yeni FPS / frame süresi örneği pencere başlığına gider)
		if (Time::beginFrame())
			m_window->setFrameStats(Time::getFrameStats());
		const Timestep timestep = Time::getDeltaTime();

		// 2) Olaylar (Input durumu olaylarla güncellenir)
		Input::s_state.beginFrame();
		m_window->pollEvents();

		if (m_minimized) {
			// Küçültülmüşken çizim yok; bir olay (ör. geri açılma) gelene kadar uyu.
			m_window->waitEvents();
			continue;
		}

		// 3) Layer'ların güncellemesi. Index ile dönülür: bir layer bu sırada başka bir layer ekleyebilir.
		{
			CATALYST_PROFILE_SCOPE("Layers::onUpdate");
			for (size_t i = 0; i < m_layerStack.size(); ++i)
				m_layerStack[i]->onUpdate(timestep);
		}

		// 4) Sahne render'ı (Faz 5: SceneRenderer)

		// 5) Debug UI (Faz 3: ImGui begin/end bunun etrafında)
		{
			CATALYST_PROFILE_SCOPE("Layers::onImGuiRender");
			for (size_t i = 0; i < m_layerStack.size(); ++i)
				m_layerStack[i]->onImGuiRender();
		}

		// 6) Present
		m_window->swapBuffers();
		CATALYST_PROFILE_FRAME();
	}
}

void Application::onEvent(Event& event) {
	// Ham cihaz durumu, layer'lardan bağımsız olarak her olayla güncellenir.
	// TODO(Faz 3/7): ImGui fareyi/klavyeyi yakaladığında oyun input bağlamı bu olayları görmemeli.
	Input::s_state.onEvent(event);

	EventDispatcher dispatcher(event);
	dispatcher.dispatch<WindowCloseEvent>([this](WindowCloseEvent& e) { return onWindowClose(e); });
	dispatcher.dispatch<FramebufferResizeEvent>([this](FramebufferResizeEvent& e) { return onFramebufferResize(e); });
	dispatcher.dispatch<WindowMinimizeEvent>([this](WindowMinimizeEvent& e) { return onWindowMinimize(e); });
	dispatcher.dispatch<WindowLostFocusEvent>([this](WindowLostFocusEvent& e) { return onWindowLostFocus(e); });

	// Üstten alta; bir layer olayı "handled" yaparsa altındakiler görmez.
	for (size_t i = m_layerStack.size(); i > 0; --i) {
		if (event.handled)
			break;
		if (i - 1 < m_layerStack.size())
			m_layerStack[i - 1]->onEvent(event);
	}
}

bool Application::onWindowClose(WindowCloseEvent&) {
	m_running = false;
	return true;
}

bool Application::onFramebufferResize(FramebufferResizeEvent& event) {
	// Küçültülünce 0x0 gelir; o durumda viewport'a dokunma.
	if (event.getWidth() > 0 && event.getHeight() > 0)
		m_renderer->onFramebufferResize(event.getWidth(), event.getHeight());
	return false;
}

bool Application::onWindowMinimize(WindowMinimizeEvent& event) {
	m_minimized = event.isMinimized();
	CATALYST_CORE_TRACE("Pencere {0}", m_minimized ? "küçültüldü" : "geri açıldı");
	return false;
}

bool Application::onWindowLostFocus(WindowLostFocusEvent&) {
	// Alt+Tab sırasında bırakılan tuşların release olayı gelmez; takılı kalmasınlar.
	Input::s_state.releaseAll();
	return false;
}
