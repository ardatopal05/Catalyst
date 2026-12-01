#include <Catalyst.h>
#include "Core/FileSystem/PathText.h"

#include "EditorInstance.h"
#include "EditorLayer.h"
#include "EditorPreferences.h"
#include "Hub/HubLayer.h"

#include <filesystem>
#include <string_view>

using namespace Catalyst;

// Catalyst Editor (roadmap Faz 7).
//
//   CatalystEditor.exe                                   Hub: son projeler, yeni proje, proje aç
//   CatalystEditor.exe --project <klasör ya da .cproject> [--rhi=opengl|vulkan]
//   CatalystEditor.exe --new-project <klasör> [--template Empty3D]   (geliştirme/test: şablondan oluşturup açar)
//   CatalystEditor.exe --project <klasör> --debug-play     Visual Studio'da F5 (pencere açmaz: açık editörü Play'e alır)
//   CatalystEditor.exe --project <klasör> --play           script'ler yüklenince Play'e gir
namespace {
	int runHub(const ApplicationCommandLineArgs& args) {
		// Hub'ın kendi küçük "projesi": pencere düzeni ve log'u kullanıcı klasöründe.
		const std::filesystem::path directory = Editor::EditorPreferences::getDirectory() / "Hub";
		std::error_code ec;
		std::filesystem::create_directories(directory / "Assets", ec);
		ApplicationSpecification specification;
		specification.name = "Catalyst Hub";
		specification.windowWidth = 1100;
		specification.windowHeight = 640;
		specification.projectDirectory = directory;
		specification.assetDirectory = "Assets";
		specification.imguiIniFile = "project://Hub.ini";
		specification.logFile = directory / "Hub.log";
		specification.commandLineArgs = args;
		Application app(specification);
		app.emplaceLayer<Editor::HubLayer>(std::filesystem::path(CATALYST_EDITOR_RESOURCES_DIR), std::filesystem::path(CATALYST_EDITOR_TEMPLATES_DIR));
		app.run();
		return 0;
	}
}

int main(int argc, char** argv) {
	const ApplicationCommandLineArgs args{ argc, argv };
	std::filesystem::path projectPath, newProject;
	std::string templateName = "Empty3D";
	bool debugPlay = false;
	for (int i = 1; i < argc; ++i) {
		const std::string_view argument = args[i];
		if (argument == "--project" && i + 1 < argc)
			projectPath = args[++i];
		else if (argument.starts_with("--project="))
			projectPath = std::filesystem::path(argument.substr(std::string_view("--project=").size()));
		else if (argument == "--new-project" && i + 1 < argc)
			newProject = args[++i];
		else if (argument == "--template" && i + 1 < argc)
			templateName = args[++i];
		else if (argument == "--debug-play")
			debugPlay = true;
	}
	if (debugPlay && !projectPath.empty())
		return Editor::DebugLauncher::run(projectPath);
	if (!newProject.empty()) {
		std::string error;
		const std::optional<Project> created = Editor::createProjectFromTemplate(newProject.parent_path(), PathText::toUtf8(newProject.filename()),
			std::filesystem::path(CATALYST_EDITOR_TEMPLATES_DIR) / templateName, &error);
		if (!created) {
			std::fprintf(stderr, "Proje oluşturulamadı (%s): %s\n", newProject.string().c_str(), error.c_str());
			return 1;
		}
		projectPath = created->getFilePath();
	}
	if (projectPath.empty())
		return runHub(args);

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
