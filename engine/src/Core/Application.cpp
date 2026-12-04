#include "Core/Application.h"
#include "Asset/EditorAssetManager.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSettings.h"
#include "Core/JobSystem.h"
#include "Platform/ComApartment.h"
#include "Platform/FileWatcher.h"
#include "Core/Assert.h"
#include "Core/CrashHandler.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Input/GameInput.h"
#include "Physics/PhysicsWorld.h"
#include "Core/Input/InputActions.h"
#include "Core/Input/InputState.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Core/Time.h"
#include "Events/ApplicationEvent.h"
#include "Platform/Window.h"
#include "Renderer/DebugDraw.h"
#include "RHI/RHIDevice.h"
#include "UI/ImGuiLayer.h"

#include <chrono>
#include <string_view>

#if defined(CATALYST_DEBUG) && defined(_MSC_VER)
	#include <crtdbg.h>
#endif

using namespace Catalyst;

namespace {
	// --rhi=opengl|vulkan|d3d12
	std::optional<GraphicsAPI> parseGraphicsAPIArgument(const ApplicationCommandLineArgs& args) {
		constexpr std::string_view prefix = "--rhi=";
		for (int i = 1; i < args.count; ++i) {
			const std::string_view argument = args[i] ? args[i] : "";
			if (!argument.starts_with(prefix))
				continue;
			const std::string_view value = argument.substr(prefix.size());
			if (value == "opengl" || value == "gl") return GraphicsAPI::OpenGL;
			if (value == "vulkan" || value == "vk") return GraphicsAPI::Vulkan;
			if (value == "d3d12" || value == "dx12") return GraphicsAPI::Direct3D12;
			CATALYST_CORE_WARN("Bilinmeyen grafik API'si: '{0}' (geçerli: opengl, vulkan, d3d12)", value);
		}
		return std::nullopt;
	}
}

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

	// 2) Log (+ çökme yakalayıcı: işlenmemiş istisnada log'a yazar ve Crashes/ altına minidump bırakır)
	Log::init(m_specification.logFile);
	CrashHandler::install();
	if (workingDirectoryError)
		CATALYST_CORE_WARN("Çalışma dizini '{0}' yapılamadı: {1}", m_specification.workingDirectory.string(), workingDirectoryError.message());
	// Ana thread'in COM apartmanı (Windows): ses motorundan önce, dosya seçme pencereleri donmasın diye (ComApartment.h).
	ComApartment::initializeMainThread();

	if (const std::optional<GraphicsAPI> fromCommandLine = parseGraphicsAPIArgument(m_specification.commandLineArgs))
		m_specification.graphicsAPI = *fromCommandLine;
	if (!RHI::Device::isSupported(m_specification.graphicsAPI)) {
		CATALYST_CORE_WARN("{0} desteklenmiyor; OpenGL ile başlatılıyor.", toString(m_specification.graphicsAPI));
		m_specification.graphicsAPI = GraphicsAPI::OpenGL;
	}
	CATALYST_CORE_INFO("'{0}' başlatılıyor (grafik API: {1})", m_specification.name, toString(m_specification.graphicsAPI));

	// 3) Sanal dosya sistemi
	FileSystem::init(m_specification.projectDirectory);
	// Projenin girdi action'ları (ProjectSettings/Input.yaml; yoksa varsayılanlar)
	InputActions::load(FileSystem::resolve("project://") / InputActions::SettingsFile);
	// Fizik ayarları ve katman adları (ProjectSettings/Physics.yaml, Layers.yaml; yoksa varsayılanlar)
	PhysicsSettings::load(FileSystem::resolve("project://") / PhysicsSettings::SettingsFile);
	Layers::load(FileSystem::resolve("project://") / Layers::SettingsFile);
	// Ses ayarları (ProjectSettings/Audio.yaml) ve ses motoru (ses kartı açılamazsa sessiz devam eder)
	AudioSettings::load(FileSystem::resolve("project://") / AudioSettings::SettingsFile);
	if (AudioEngine::initialize())
		AudioEngine::applySettings(AudioSettings::getProject());

	// 4) Pencere (API'ye özel pencere ayarlarını RHI verir)
	WindowSpecification windowSpecification;
	windowSpecification.title = m_specification.name;
	windowSpecification.width = m_specification.windowWidth;
	windowSpecification.height = m_specification.windowHeight;
	windowSpecification.fullscreen = m_specification.fullscreen;
	windowSpecification.showFrameStats = m_specification.showFrameStats;
	const GraphicsAPI api = m_specification.graphicsAPI;
	m_window = std::make_unique<Window>(windowSpecification, [api] { RHI::Device::applyWindowHints(api); });
	if (!m_window->isValid()) {
		CATALYST_CORE_CRITICAL("Pencere oluşturulamadı; uygulama başlatılamıyor.");
		return false;
	}
	m_window->setEventCallback([this](Event& event) { onEvent(event); });

	// 5) RHI cihazı. İstenen API (ör. --rhi=vulkan) başlatılamazsa OpenGL'e düşülür (pencere GL ayarlarıyla yeniden açılır).
	m_device = std::make_unique<RHI::Device>(api, *m_window);
	if (!m_device->isValid() && api != GraphicsAPI::OpenGL) {
		CATALYST_CORE_ERROR("{0} başlatılamadı; OpenGL ile devam ediliyor.", toString(api));
		auto window = std::make_unique<Window>(m_window->captureSpecification(), [] { RHI::Device::applyWindowHints(GraphicsAPI::OpenGL); });
		if (window->isValid()) {
			window->setEventCallback([this](Event& event) { onEvent(event); });
			m_window = std::move(window);
			if (m_device->attachBackend(GraphicsAPI::OpenGL, *m_window))
				m_specification.graphicsAPI = GraphicsAPI::OpenGL;
		}
	}
	if (!m_device->isValid()) {
		CATALYST_CORE_CRITICAL("Grafik cihazı oluşturulamadı; uygulama başlatılamıyor.");
		return false;
	}
	m_device->setVSync(m_specification.vsync);
	m_device->resizeSwapchain(m_window->getFramebufferWidth(), m_window->getFramebufferHeight());
	updateWindowGraphicsInfo();

	// 6) İş parçacıkları ve asset'ler (asset klasörü taranır; asset'ler ilk istendiğinde yüklenir)
	m_jobs = std::make_unique<JobSystem>();
	m_assets = std::make_unique<EditorAssetManager>(m_device.get(), m_jobs.get());
	AssetManager::setCurrent(m_assets.get());
	const std::filesystem::path assetRoot = FileSystem::resolve("project://") / m_specification.assetDirectory;
	m_assets->openProject(assetRoot, FileSystem::resolve("project://Library"));
	for (const std::filesystem::path& directory : { FileSystem::resolve("engine://"), assetRoot }) {
		auto watcher = std::make_unique<FileWatcher>(directory);
		if (watcher->isValid())
			m_fileWatchers.push_back(std::move(watcher));
	}

	// 7) ImGui (en üstte overlay: olayları ilk o görür)
	if (m_specification.enableImGui)
		m_imguiLayer = static_cast<ImGuiLayer*>(pushOverlay(std::make_unique<ImGuiLayer>()));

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

		// Ters sırada: Layer'lar (en üstten) -> RHI cihazı -> Window -> FileSystem -> Log.
		// GPU kaynakları, sahibi olan context (pencere) yok edilmeden önce serbest bırakılır.
		while (!m_layerStack.empty()) {
			std::unique_ptr<Layer> layer = m_layerStack.popTop();
			layer->onDetach();
		}
		m_imguiLayer = nullptr;
		// Sahneler (ve fizik dünyaları) layer'larla gitti: Jolt'un iş parçacıkları burada kapanır (DLL boşaltılırken değil).
		PhysicsWorld::shutdownRuntime();
		AudioEngine::shutdown();
		m_fileWatchers.clear();
		m_assets.reset();
		m_jobs.reset();
		m_device.reset();
		m_window.reset();
		ComApartment::shutdownMainThread();
		FileSystem::shutdown();
		CrashHandler::uninstall();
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

void Application::requestGraphicsAPI(GraphicsAPI api) {
	m_pendingGraphicsAPI = api;
}

void Application::recreateGraphicsDevice() {
	m_pendingGraphicsAPI = getGraphicsAPI();
}

GraphicsAPI Application::getGraphicsAPI() const {
	return m_device ? m_device->getAPI() : GraphicsAPI::None;
}

void Application::run() {
	if (!m_running) {
		CATALYST_CORE_ERROR("Application::run: uygulama başlatılamadığı için döngü çalıştırılmıyor.");
		return;
	}

	// Bir önceki frame'in aşama süreleri (GPU bekleme / CPU işi / gönderme): darboğazın nerede olduğunu gösterir.
	using Clock = std::chrono::steady_clock;
	const auto seconds = [](Clock::time_point from, Clock::time_point to) { return std::chrono::duration<float>(to - from).count(); };
	FramePhases lastPhases;

	while (m_running) {
		// 1) Zaman (yarım saniyede bir yeni FPS / frame süresi örneği pencere başlığına gider)
		// İstatistikler gerçek (sınırlanmamış) süreyle tutulur: takılmalar gizlenmesin.
		if (getFrameStatsCounter().addFrame(Time::beginFrame(), lastPhases)) {
			updateWindowGraphicsInfo();
			m_window->setFrameStats(getFrameStats());
		}
		const Timestep timestep = Time::getUnscaledDeltaTime();

		// 2) Olaylar (Input durumu olaylarla güncellenir), gamepad'ler ve action'lar
		InputState::getGlobal().beginFrame();
		m_window->pollEvents();
		m_window->pollGamepads(InputState::getGlobal());
		InputActions::update(InputState::getGlobal(), GameInput::isEnabled());

		if (m_minimized) {
			// Küçültülmüşken çizim yok; bir olay (ör. geri açılma) gelene kadar uyu.
			lastPhases = {};
			m_window->waitEvents();
			continue;
		}

		const Clock::time_point waitStart = Clock::now();
		m_device->beginFrame();
		const Clock::time_point cpuStart = Clock::now();
		// Değişen dosyalar (shader, texture, materyal, model) ve arka planda biten asset yüklemeleri GPU'ya.
		processFileChanges();
		m_assets->update();
		// ImGui frame'i layer güncellemelerinden önce başlar: layer'lar onUpdate'te de ImGui'yi (ör. WantCaptureMouse) kullanabilir.
		if (m_imguiLayer)
			m_imguiLayer->begin(timestep.getSeconds());

		// 3) Layer'ların güncellemesi (şimdilik çizim de burada). Index ile dönülür: bir layer bu sırada
		// başka bir layer ekleyebilir.
		{
			CATALYST_PROFILE_SCOPE("Layers::onUpdate");
			for (size_t i = 0; i < m_layerStack.size(); ++i)
				m_layerStack[i]->onUpdate(timestep);
		}
		AudioEngine::update(timestep.getSeconds());

		// 4) Sahne render'ı (Faz 5: SceneRenderer)

		// 5) Debug UI: layer'ların ImGui pencereleri, sonra ImGui'nin swapchain'e çizimi
		{
			CATALYST_PROFILE_SCOPE("Layers::onImGuiRender");
			for (size_t i = 0; i < m_layerStack.size(); ++i)
				m_layerStack[i]->onImGuiRender();
		}
		if (m_imguiLayer)
			m_imguiLayer->end(m_device->getCommandList());

		// 6) Gönder + present
		const Clock::time_point submitStart = Clock::now();
		m_device->endFrame();
		const Clock::time_point frameEnd = Clock::now();
		lastPhases = { seconds(waitStart, cpuStart), seconds(cpuStart, submitStart), seconds(submitStart, frameEnd) };
		// Bu frame'in debug çizgileri çizildi (ya da çizecek kimse yoktu): birikmesinler.
		DebugDraw::clear();
		CATALYST_PROFILE_FRAME();

		// 7) Frame sınırında: istenmişse grafik API'si değişimi / cihazın yeniden oluşturulması
		if (m_pendingGraphicsAPI)
			applyPendingGraphicsAPIChange();
	}
}

void Application::applyPendingGraphicsAPIChange() {
	const GraphicsAPI target = *m_pendingGraphicsAPI;
	m_pendingGraphicsAPI.reset();
	const GraphicsAPI previous = m_device->getAPI();

	if (!RHI::Device::isSupported(target)) {
		CATALYST_CORE_ERROR("{0} desteklenmiyor; {1} ile devam ediliyor.", toString(target), toString(previous));
		return;
	}

	CATALYST_PROFILE_SCOPE("Application::switchGraphicsAPI");
	const auto start = std::chrono::steady_clock::now();
	CATALYST_CORE_INFO("Grafik cihazı yeniden oluşturuluyor: {0} -> {1}", toString(previous), toString(target));

	// 1) Eski backend'in bütün GPU nesneleri yıkılır (eski context hâlâ geçerliyken). Kayıtlar ve handle'lar yaşar.
	m_device->releaseBackend();

	// 2) Pencere: OpenGL pencereye kalıcı olarak bağlanır (pixel format), bu yüzden GL'e girişte/çıkışta pencere
	// yeniden oluşturulur. Yenisi aynı konum/boyut/tam ekran durumuyla açılır; eski pencere ancak sonra kapanır.
	auto recreateWindow = [this](GraphicsAPI api) {
		auto window = std::make_unique<Window>(m_window->captureSpecification(), [api] { RHI::Device::applyWindowHints(api); });
		if (!window->isValid())
			return false;
		window->setEventCallback([this](Event& event) { onEvent(event); });
		m_window = std::move(window);
		return true;
	};
	const bool needsNewWindow = previous == GraphicsAPI::OpenGL || target == GraphicsAPI::OpenGL;

	// 3) Yeni backend + bütün kaynakların desc'lerinden yeniden kurulması. Başarısız olursa önceki API'ye dön.
	bool attached = (!needsNewWindow || recreateWindow(target)) && m_device->attachBackend(target, *m_window);
	GraphicsAPI active = target;
	if (!attached && target != previous) {
		CATALYST_CORE_ERROR("{0} başlatılamadı; {1} ile devam ediliyor.", toString(target), toString(previous));
		// Pencere hedef API'nin ayarlarıyla açılmış olabilir; önceki API için yeniden aç.
		attached = (!needsNewWindow || recreateWindow(previous)) && m_device->attachBackend(previous, *m_window);
		active = previous;
	}
	if (!attached) {
		CATALYST_CORE_CRITICAL("Grafik cihazı yeniden oluşturulamadı; uygulama kapatılıyor.");
		m_running = false;
		return;
	}

	m_specification.graphicsAPI = active;
	m_minimized = false;
	m_device->resizeSwapchain(m_window->getFramebufferWidth(), m_window->getFramebufferHeight());
	InputState::getGlobal().releaseAll();
	updateWindowGraphicsInfo();

	const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	CATALYST_CORE_INFO("Grafik cihazı hazır: {0} ({1:.0f} ms)", toString(active), milliseconds);

	// Dosyadan gelen büyük asset verileri (texture, model) yeniden yüklenir; handle'lar aynı kalır.
	m_assets->onDeviceRecreated();

	GraphicsDeviceRecreatedEvent event(previous, active);
	dispatchToLayers(event);
}

void Application::processFileChanges() {
	for (const std::unique_ptr<FileWatcher>& watcher : m_fileWatchers) {
		const std::vector<FileChange> changes = watcher->poll();
		if (changes.empty())
			continue;
		// Önce shader'lar (RHI), sonra onları kullanan materyaller ve diğer asset'ler.
		const std::vector<RHI::ShaderHandle> reloaded = m_device->onFilesChanged(changes);
		if (!reloaded.empty())
			m_assets->onShadersReloaded(reloaded);
		m_assets->onFilesChanged(changes);
	}
}

AssetManager& Application::getAssetManager() {
	return *m_assets;
}

void Application::updateWindowGraphicsInfo() {
	// Validation açıkken (Debug'da Vulkan) FPS'in neden düşük olduğu başlıkta görünsün.
	const std::string api = std::string(toString(m_device->getAPI())) + (m_device->getInfo().validation ? " + validation" : "");
	m_window->setGraphicsInfo(api, m_device->isVSync());
}

void Application::onEvent(Event& event) {
	// Ham cihaz durumu, layer'lardan bağımsız olarak her olayla güncellenir.
	// Oyunun bunları görüp görmediğini GameInput belirler (editörde yalnızca Play'de, Oyun görünümü odaktayken).
	InputState::getGlobal().onEvent(event);

	EventDispatcher dispatcher(event);
	dispatcher.dispatch<WindowCloseEvent>([this](WindowCloseEvent& e) { return onWindowClose(e); });
	dispatcher.dispatch<FramebufferResizeEvent>([this](FramebufferResizeEvent& e) { return onFramebufferResize(e); });
	dispatcher.dispatch<WindowMinimizeEvent>([this](WindowMinimizeEvent& e) { return onWindowMinimize(e); });
	dispatcher.dispatch<WindowLostFocusEvent>([this](WindowLostFocusEvent& e) { return onWindowLostFocus(e); });

	dispatchToLayers(event);
}

void Application::dispatchToLayers(Event& event) {
	// Üstten alta; bir layer olayı "handled" yaparsa altındakiler görmez.
	for (size_t i = m_layerStack.size(); i > 0; --i) {
		if (event.handled)
			break;
		if (i - 1 < m_layerStack.size())
			m_layerStack[i - 1]->onEvent(event);
	}
}

bool Application::onWindowClose(WindowCloseEvent& event) {
	// Önce layer'lar görür: biri olayı işlerse (ör. editör "kaydedilmemiş değişiklikler" sorusunu soruyor) kapanma iptal
	// edilir; o layer sonra kendisi close() çağırır.
	dispatchToLayers(event);
	if (!event.handled)
		m_running = false;
	return true;
}

bool Application::onFramebufferResize(FramebufferResizeEvent& event) {
	// Küçültülünce 0x0 gelir; o durumda swapchain'e dokunma.
	if (event.getWidth() > 0 && event.getHeight() > 0) {
		m_device->resizeSwapchain(event.getWidth(), event.getHeight());
		// Tam ekran geçişinde bazı sürücüler swap interval'ı sıfırlar.
		m_device->setVSync(m_device->isVSync());
	}
	return false;
}

bool Application::onWindowMinimize(WindowMinimizeEvent& event) {
	m_minimized = event.isMinimized();
	CATALYST_CORE_TRACE("Pencere {0}", m_minimized ? "küçültüldü" : "geri açıldı");
	return false;
}

bool Application::onWindowLostFocus(WindowLostFocusEvent&) {
	// Alt+Tab sırasında bırakılan tuşların release olayı gelmez; takılı kalmasınlar.
	InputState::getGlobal().releaseAll();
	return false;
}
