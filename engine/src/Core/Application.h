#pragma once
#include "Core/Base.h"
#include "Core/LayerStack.h"
#include "Renderer/GraphicsAPI.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace Catalyst {
	class Event;
	class GraphicsContext;
	class Renderer;
	class Window;
	class WindowCloseEvent;
	class FramebufferResizeEvent;
	class WindowMinimizeEvent;
	class WindowLostFocusEvent;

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
		// Pencere başlığında FPS / frame süresi / vsync. Dist dışında varsayılan açık;
		// çalışırken Window::setShowFrameStats ile değiştirilebilir.
#ifdef CATALYST_DIST
		bool showFrameStats = false;
#else
		bool showFrameStats = true;
#endif
		GraphicsAPI graphicsAPI = GraphicsAPI::OpenGL;
		// Boş değilse uygulama başlarken çalışma dizini buraya alınır (log dosyası ve project:// buna göre).
		std::filesystem::path workingDirectory;
		std::filesystem::path logFile = "Catalyst.log";
		ApplicationCommandLineArgs commandLineArgs;
	};

	// Motorun uygulama nesnesi. Kullanıcı bundan türetmez: bir ApplicationSpecification ile oluşturur,
	// Layer'ları ekler ve run() çağırır.
	//
	// Başlatma sırası (ve kapanışta tersi):
	//   çalışma dizini -> Log -> FileSystem -> Window + GraphicsContext -> Renderer -> (Faz 3: ImGui) -> Layer'lar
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

		Window& getWindow() { return *m_window; }
		Renderer& getRenderer() { return *m_renderer; }
		const ApplicationSpecification& getSpecification() const { return m_specification; }
		bool isRunning() const { return m_running; }

		static Application& get();
	private:
		bool init();
		void shutdown();

		void onEvent(Event& event);
		bool onWindowClose(WindowCloseEvent& event);
		bool onFramebufferResize(FramebufferResizeEvent& event);
		bool onWindowMinimize(WindowMinimizeEvent& event);
		bool onWindowLostFocus(WindowLostFocusEvent& event);

		ApplicationSpecification m_specification;
		std::unique_ptr<GraphicsContext> m_graphicsContext;
		std::unique_ptr<Window> m_window;
		std::unique_ptr<Renderer> m_renderer;
		LayerStack m_layerStack;

		bool m_running = false;
		bool m_minimized = false;
		bool m_shutDown = false;

		static Application* s_instance;
	};
}
