#include <Catalyst.h>

using namespace Catalyst;

class Program : public CatalystApplication {
	Renderer& app = getRenderer();
public:
		void start() override {
			app.init();
		}
		void update() override {
			if (Input::isKeyPressed(Key::Escape)) {
				close();
			}
			app.setClearColor(0.8f, 0.8f, 0.9f, 1.0f);
			app.clear();
		}
};

CatalystApplication* CreateApplication() {
	return new Program();
}
#include <EntryPoint.h>