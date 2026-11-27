#include <Catalyst.h>

using namespace Catalyst;

class Program : public CatalystApplication {
public:
	void start() override {
		// Renderer motor tarafından başlatıldı; burada yalnızca oyun/test kodu başlar.
		CATALYST_INFO("Sandbox started.");
	}

	void update() override {
		if (Input::isKeyPressed(Key::Escape)) {
			close();
		}

		Renderer& renderer = getRenderer();
		renderer.setClearColor(0.5f, 0.7f, 0.9f, 1.0f);
		renderer.clear();

		renderer.drawIndexed(Primitive::Triangle);
		renderer.drawIndexed(Primitive::Quad, { 0.2f, 0.8f, 0.4f, 1.0f });
	}
};

CatalystApplication* CreateApplication() {
	return new Program();
}
#include <EntryPoint.h>
