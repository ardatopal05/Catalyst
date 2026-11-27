#include <Catalyst.h>

using namespace Catalyst;

// Motor geliştirme / test alanı. Kullanıcının son modeli değil (o Faz 5'te Behaviour olacak).
class SandboxLayer : public Layer {
public:
	SandboxLayer() : Layer("SandboxLayer") {}

	void onAttach() override {
		CATALYST_INFO("SandboxLayer eklendi. Esc: çıkış, Space: tek frame testi, V: vsync, F3: başlıktaki istatistikler, F11: tam ekran");
	}

	void onDetach() override {
		CATALYST_INFO("SandboxLayer çıkarıldı.");
	}

	void onUpdate(Timestep /*ts*/) override {
		CATALYST_PROFILE_FUNCTION();
		Window& window = Application::get().getWindow();

		if (Input::isKeyDown(Key::Escape))
			Application::get().close();

		// isKeyDown tek bir frame true döner; isKeyUp bırakıldığı frame true döner.
		if (Input::isKeyDown(Key::Space))
			CATALYST_INFO("Space basıldı (frame {0})", Time::getFrameCount());
		if (Input::isKeyUp(Key::Space))
			CATALYST_INFO("Space bırakıldı (frame {0})", Time::getFrameCount());

		if (Input::isKeyDown(Key::V)) {
			window.setVSync(!window.isVSync());
			CATALYST_INFO("VSync {0}", window.isVSync() ? "açık" : "kapalı");
		}
		if (Input::isKeyDown(Key::F3))
			window.setShowFrameStats(!window.isShowingFrameStats());
		if (Input::isKeyDown(Key::F11))
			window.setFullscreen(!window.isFullscreen());

		Renderer& renderer = Application::get().getRenderer();
		renderer.setClearColor(0.5f, 0.7f, 0.9f, 1.0f);
		renderer.clear();

		renderer.drawIndexed(Primitive::Triangle);
		renderer.drawIndexed(Primitive::Quad, { 0.2f, 0.8f, 0.4f, 1.0f });
	}

	void onEvent(Event& event) override {
		if (event.getEventType() == EventType::FramebufferResize || event.getEventType() == EventType::WindowMinimize)
			CATALYST_TRACE("{0}", event.toString());
	}
};

int main(int argc, char** argv) {
	ApplicationSpecification specification;
	specification.name = "Catalyst Sandbox";
	specification.windowWidth = 1280;
	specification.windowHeight = 720;
	specification.commandLineArgs = { argc, argv };

	Application app(specification);
	app.emplaceLayer<SandboxLayer>();
	app.run();
}
