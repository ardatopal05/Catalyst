#include <Catalyst.h>

#include "RenderTests.h"
#include "RhiTests.h"
#include "SandboxLayer.h"

using namespace Catalyst;

// Motor geliştirme / test alanı. Oyun kodu scripts/ altındaki Behaviour'lardır; burası onları içeren sahneyi
// çalıştıran host (Faz 7'de editör, Faz 12'de oyun player'ı bu işi yapacak).
int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
	ApplicationSpecification specification;
	//specification.name = "Catalyst Sandbox";
	//specification.windowWidth = 1280;
	//specification.windowHeight = 720;
	//specification.commandLineArgs = { argc, argv };
	// project:// = sandbox klasörü (assets/, Library/ShaderCache, imgui.ini); exe nereden çalıştırılırsa çalıştırılsın.
	specification.projectDirectory = CATALYST_SANDBOX_PROJECT_DIR;
	// Asset'ler (texture, materyal, model, sahne; .meta'larıyla): sandbox/assets.
	specification.assetDirectory = "assets";
	// Komut satırı: --rhi=opengl|vulkan (başlangıç grafik API'si), --render-tests [--update-references], --rhi-tests,
	// --api-switch-test=N, --log-frame-stats (frame istatistikleri iki saniyede bir log'a).
	specification.commandLineArgs = { argc, argv };
	bool updateReferences = false;
	const bool renderTests = RenderTestLayer::isRequested(specification.commandLineArgs, updateReferences);
	const bool rhiTests = !renderTests && RhiTestLayer::isRequested(specification.commandLineArgs);
	Application app(specification);
	if (renderTests)
		app.emplaceLayer<RenderTestLayer>(updateReferences);
	else if (rhiTests)
		app.emplaceLayer<RhiTestLayer>();
	else
		app.emplaceLayer<SandboxLayer>();
	app.run();
	if (renderTests)
		return RenderTestLayer::getExitCode();
	return rhiTests ? RhiTestLayer::getExitCode() : 0;
}
