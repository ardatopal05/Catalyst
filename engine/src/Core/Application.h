#pragma once
#include "Core/Base.h"
#include "Core/LayerStack.h"
#include "RHI/GraphicsAPI.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst {
	class Event;
	class Window;
	class WindowCloseEvent;
	class FramebufferResizeEvent;
	class WindowMinimizeEvent;
	class WindowLostFocusEvent;
	class ImGuiLayer;
	class AssetManager;
	class EditorAssetManager;
	class JobSystem;
	class FileWatcher;
	namespace RHI { class Device; }

	struct ApplicationCommandLineArgs {
		int count = 0;
		char** args = nullptr;

		const char* operator[](int index) const { return (index >= 0 && index < count) ? args[index] : nullptr; }
	};

	struct ApplicationSpecification {
		std::string name = "Catalyst Application";	// pencere başlığı da budur
		uint32_t windowWidth = 1280;
		uint32_t windowHeight = 720;
		bool vsync = true;
		bool fullscreen = false;
		// Pencere başlığında FPS / frame süresi / grafik API'si / vsync. Dist dışında varsayılan açık;
		// çalışırken Window::setShowFrameStats ile değiştirilebilir.
#ifdef CATALYST_DIST
		bool showFrameStats = false;
#else
		bool showFrameStats = true;
#endif
		// Başlangıç grafik API'si. Komut satırındaki --rhi=opengl|vulkan|d3d12 bunu geçersiz kılar.
		// Çalışırken Application::requestGraphicsAPI ile değiştirilebilir.
		GraphicsAPI graphicsAPI = GraphicsAPI::OpenGL;
		// Boş değilse uygulama başlarken çalışma dizini buraya alınır (log dosyası buna göre).
		std::filesystem::path workingDirectory;
		// project:// kökü (asset'ler, Library/ShaderCache, imgui.ini). Boşsa çalışma dizini. Faz 7'de proje sistemi.
		std::filesystem::path projectDirectory;
		// Projenin asset klasörü, project:// köküne göre (taranır, .meta'lar burada). Import önbelleği project://Library.
		std::filesystem::path assetDirectory = "Assets";
		// Dear ImGui (debug UI, editör). Kapalıysa ImGui çağrıları yapılmamalı.
		bool enableImGui = true;
		// ImGui'nin pencere düzeni dosyası (sanal yol). Editör proje başına Library'de tutar.
		std::string imguiIniFile = "project://imgui.ini";
		std::filesystem::path logFile = "Catalyst.log";
		ApplicationCommandLineArgs commandLineArgs;
	};

	// Motorun uygulama nesnesi. Kullanıcı bundan türetmez: bir ApplicationSpecification ile oluşturur,
	// Layer'ları ekler ve run() çağırır.
	//
	// Başlatma sırası (ve kapanışta tersi):
	//   çalışma dizini -> Log -> FileSystem -> Window -> RHI Device -> JobSystem + AssetManager -> ImGui -> Layer'lar
	//
	// Bir frame: olaylar -> Device::beginFrame -> ImGui frame'i başlar -> Layer::onUpdate -> Layer::onImGuiRender
	//   -> ImGui swapchain'e çizilir -> Device::endFrame (present) -> (istenmişse) grafik API değişimi
	class CATALYST_API Application {
	public:
		explicit Application(const ApplicationSpecification& specification);
		virtual ~Application();
		Application(const Application&) = delete;
		Application& operator=(const Application&) = delete;

		// Pencere kapanana ya da close() çağrılana kadar ana döngüyü çalıştırır.
		void run();
		void close();

		// Layer'ı yığına ekler ve onAttach() çağırır. Dönen pointer, layer yığında olduğu sürece geçerlidir.
		Layer* pushLayer(std::unique_ptr<Layer> layer);
		Layer* pushOverlay(std::unique_ptr<Layer> overlay);
		template<typename T, typename... Args>
		T* emplaceLayer(Args&&... args) { return static_cast<T*>(pushLayer(std::make_unique<T>(std::forward<Args>(args)...))); }
		template<typename T, typename... Args>
		T* emplaceOverlay(Args&&... args) { return static_cast<T*>(pushOverlay(std::make_unique<T>(std::forward<Args>(args)...))); }

		// onDetach() çağırır ve sahipliği geri verir.
		std::unique_ptr<Layer> popLayer(Layer* layer);
		std::unique_ptr<Layer> popOverlay(Layer* overlay);

		// Grafik API'sini çalışırken değiştirir (roadmap 2.7). Geçiş frame sonunda yapılır: GPU boşaltılır, pencere ve
		// cihaz yeniden oluşturulur, bütün GPU kaynakları yeniden kurulur; RHI handle'ları geçerli kalır.
		// Ardından layer'lara GraphicsDeviceRecreatedEvent gider. Desteklenmeyen API istenirse hiçbir şey değişmez.
		void requestGraphicsAPI(GraphicsAPI api);
		// Cihazı aynı API ile yeniden oluşturur (cihaz kaybından kurtulma yolunun testi).
		void recreateGraphicsDevice();
		GraphicsAPI getGraphicsAPI() const;

		// Pencere grafik API'si değişince yeniden oluşturulur: referansını frame'ler arasında saklama.
		Window& getWindow() { return *m_window; }
		RHI::Device& getGraphicsDevice() { return *m_device; }
		// enableImGui kapalıysa nullptr.
		ImGuiLayer* getImGuiLayer() { return m_imguiLayer; }
		AssetManager& getAssetManager();
		JobSystem& getJobSystem() { return *m_jobs; }
		const ApplicationSpecification& getSpecification() const { return m_specification; }
		bool isRunning() const { return m_running; }

		static Application& get();
	private:
		bool init();
		void shutdown();
		void applyPendingGraphicsAPIChange();
		void updateWindowGraphicsInfo();
		void processFileChanges();

		void onEvent(Event& event);
		void dispatchToLayers(Event& event);
		bool onWindowClose(WindowCloseEvent& event);
		bool onFramebufferResize(FramebufferResizeEvent& event);
		bool onWindowMinimize(WindowMinimizeEvent& event);
		bool onWindowLostFocus(WindowLostFocusEvent& event);

		ApplicationSpecification m_specification;
		std::unique_ptr<Window> m_window;
		std::unique_ptr<RHI::Device> m_device;
		std::unique_ptr<JobSystem> m_jobs;
		std::unique_ptr<EditorAssetManager> m_assets;
		// Motorun asset klasörü (shader'lar) ve projenin asset klasörü: değişen dosyalar anında yeniden yüklenir.
		std::vector<std::unique_ptr<FileWatcher>> m_fileWatchers;
		LayerStack m_layerStack;
		ImGuiLayer* m_imguiLayer = nullptr;	// layer yığınında (overlay)

		std::optional<GraphicsAPI> m_pendingGraphicsAPI;
		bool m_running = false;
		bool m_minimized = false;
		bool m_shutDown = false;

		static Application* s_instance;
	};
}
