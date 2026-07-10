#include <Catalyst.h>

using namespace Catalyst;

class Program : public CatalystApplication {
	Renderer& app = getRenderer();
	std::unique_ptr<Shader>m_shader;
public:
		void start() override {
			app.init();
			m_shader = Shader::createDefault();
		}
		void update() override {
			if (Input::isKeyPressed(Key::Escape)) {
				close();
			}
			app.setClearColor(0.5f, 0.7f, 0.9f, 1.0f);
			app.clear();
			m_shader->bind();
			m_shader->setFloat4("u_Color", { 0.9f, 0.3f, 0.2f, 1.0f });
			app.drawIndexed(Mesh::createTriangle());
		}
};

CatalystApplication* CreateApplication() {
	return new Program();
}
#include <EntryPoint.h>