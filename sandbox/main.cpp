#include <Catalyst.h>

class Program : public Catalyst::CatalystApplication {
	Catalyst::Renderer& app = getRenderer();
public:
		void start() override {
			app.init();
		}
		void update() override {
			app.clear();
			app.setClearColor(0.5f, 0.8f, 0.9f, 1.0f);
		}
};

Catalyst::CatalystApplication* CreateApplication() {
	return new Program();
}
#include <EntryPoint.h>