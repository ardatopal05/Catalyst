#include <Catalyst.h>

#include "EditorLayer.h"

#include <filesystem>
#include <string_view>

using namespace Catalyst;

// Catalyst Editor (roadmap Faz 7).
//
//   CatalystEditor.exe --project <klasör ya da .cproject> [--rhi=opengl|vulkan]
//
// Proje verilmezse (Hub Faz 7'nin sonunda gelecek) geliştirme projesi olarak sandbox açılır.
int main(int argc, char** argv) {
	const ApplicationCommandLineArgs args{ argc, argv };
	std::filesystem::path projectPath;
	for (int i = 1; i < argc; ++i) {
		const std::string_view argument = args[i];
		if (argument == "--project" && i + 1 < argc)
			projectPath = args[++i];
		else if (argument.starts_with("--project="))
			projectPath = std::filesystem::path(argument.substr(std::string_view("--project=").size()));
	}
	if (projectPath.empty())
		projectPath = CATALYST_EDITOR_DEFAULT_PROJECT;

	std::string error;
	std::optional<Project> project = Project::load(projectPath, &error);
	if (!project) {
		std::fprintf(stderr, "Proje açılamadı (%s): %s\n", projectPath.string().c_str(), error.c_str());
		return 1;
	}

	ApplicationSpecification specification;
	specification.name = "Catalyst Editor";
	specification.windowWidth = 1600;
	specification.windowHeight = 900;
	specification.projectDirectory = project->getRoot();
	specification.assetDirectory = project->getSettings().assetsDirectory;
	specification.graphicsAPI = project->getSettings().graphicsAPI;	// komut satırındaki --rhi bunu geçersiz kılar
	// Editörün pencere düzeni ve log'u projenin Library klasöründe (git'e girmez).
	std::error_code ec;
	std::filesystem::create_directories(project->getLibraryDirectory(), ec);
	specification.imguiIniFile = "project://Library/EditorLayout.ini";
	specification.logFile = project->getLibraryDirectory() / "Editor.log";
	specification.commandLineArgs = args;

	Application app(specification);
	app.emplaceLayer<Editor::EditorLayer>(std::move(*project), std::filesystem::path(CATALYST_EDITOR_RESOURCES_DIR));
	app.run();
	return Editor::EditorLayer::getExitCode();
}
