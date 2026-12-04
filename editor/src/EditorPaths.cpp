#include "EditorPaths.h"

#include "Platform/SharedLibrary.h"

namespace fs = std::filesystem;
using namespace Catalyst::Editor;

namespace {
	bool isEngineRoot(const fs::path& directory) {
		std::error_code ec;
		return fs::is_directory(directory / "editor" / "resources", ec) && fs::is_directory(directory / "engine" / "include", ec);
	}

	fs::path findEngineRoot() {
		fs::path directory = Catalyst::Platform::getModulePath(nullptr).parent_path();
		for (int i = 0; i < 5 && !directory.empty(); ++i) {
			if (isEngineRoot(directory))
				return directory.lexically_normal();
			if (directory == directory.parent_path())
				break;
			directory = directory.parent_path();
		}
		return fs::path(CATALYST_ENGINE_ROOT_DIR).lexically_normal();
	}
}

const fs::path& EditorPaths::getEngineRoot() {
	static const fs::path s_root = findEngineRoot();
	return s_root;
}
