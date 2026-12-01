#include "Core/FileSystem/FileSystem.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"

#include <fstream>
#include <sstream>
#include <unordered_map>

using namespace Catalyst;

namespace {
	std::unordered_map<std::string, std::filesystem::path>& mounts() {
		static std::unordered_map<std::string, std::filesystem::path> s_mounts;
		return s_mounts;
	}

	constexpr std::string_view SchemeSeparator = "://";

	// Motorun asset klasörünü bulur: önce derleme sırasında gömülen yol, sonra çalışma dizininden yukarı doğru arama.
	std::filesystem::path findEngineAssetRoot() {
#ifdef CATALYST_ENGINE_ASSET_DIR
		std::filesystem::path fromDefine = CATALYST_ENGINE_ASSET_DIR;
		if (std::filesystem::exists(fromDefine))
			return fromDefine;
		CATALYST_CORE_WARN("CATALYST_ENGINE_ASSET_DIR ('{0}') bulunamadı, çalışma dizinine göre aranacak.", fromDefine.string());
#endif
		std::filesystem::path dir = std::filesystem::current_path();
		for (int i = 0; i < 6; ++i) {
			std::filesystem::path candidate = dir / "engine" / "assets";
			if (std::filesystem::exists(candidate))
				return candidate;
			if (!dir.has_parent_path() || dir == dir.parent_path())
				break;
			dir = dir.parent_path();
		}

		CATALYST_CORE_ERROR("Engine asset kök dizini bulunamadı! CATALYST_ENGINE_ASSET_DIR tanımını kontrol et.");
		return std::filesystem::path("engine/assets");
	}
}

void FileSystem::init(const std::filesystem::path& projectRoot) {
	mount(EngineScheme, findEngineAssetRoot());
	// TODO(Faz 7): proje sistemi geldiğinde project:// açılan projenin klasörüne bağlanacak.
	std::error_code ec;
	if (!projectRoot.empty() && std::filesystem::is_directory(projectRoot, ec)) {
		mount(ProjectScheme, projectRoot);
		return;
	}
	if (!projectRoot.empty())
		CATALYST_CORE_WARN("FileSystem: proje klasörü '{0}' bulunamadı; project:// çalışma dizinine bağlanıyor.", PathText::toUtf8(projectRoot));
	mount(ProjectScheme, std::filesystem::current_path());
}

void FileSystem::shutdown() {
	mounts().clear();
}

void FileSystem::mount(std::string_view scheme, const std::filesystem::path& root) {
	std::filesystem::path normalized = std::filesystem::absolute(root).lexically_normal();
	CATALYST_CORE_TRACE("FileSystem: {0}:// -> {1}", scheme, PathText::toUtf8(normalized));
	mounts()[std::string(scheme)] = std::move(normalized);
}

void FileSystem::unmount(std::string_view scheme) {
	mounts().erase(std::string(scheme));
}

bool FileSystem::isMounted(std::string_view scheme) {
	return mounts().contains(std::string(scheme));
}

std::optional<std::filesystem::path> FileSystem::getMountRoot(std::string_view scheme) {
	auto it = mounts().find(std::string(scheme));
	if (it == mounts().end())
		return std::nullopt;
	return it->second;
}

bool FileSystem::isVirtualPath(std::string_view path) {
	return path.find(SchemeSeparator) != std::string_view::npos;
}

std::filesystem::path FileSystem::resolve(std::string_view virtualPath) {
	const size_t separator = virtualPath.find(SchemeSeparator);
	if (separator == std::string_view::npos)
		return PathText::fromUtf8(virtualPath).lexically_normal();

	const std::string_view scheme = virtualPath.substr(0, separator);
	const std::string_view relative = virtualPath.substr(separator + SchemeSeparator.size());

	auto it = mounts().find(std::string(scheme));
	if (it == mounts().end()) {
		CATALYST_CORE_ERROR("FileSystem: bilinmeyen scheme '{0}://' ({1})", scheme, virtualPath);
		return {};
	}

	const std::filesystem::path& root = it->second;
	std::filesystem::path resolved = (root / PathText::fromUtf8(relative)).lexically_normal();

	// "engine://../../x" gibi kökün dışına çıkan yollar reddedilir.
	const std::filesystem::path fromRoot = resolved.lexically_relative(root);
	if (fromRoot.empty() || *fromRoot.begin() == "..") {
		CATALYST_CORE_ERROR("FileSystem: '{0}' bağlandığı kökün dışına çıkıyor.", virtualPath);
		return {};
	}
	return resolved;
}

bool FileSystem::exists(std::string_view virtualPath) {
	const std::filesystem::path path = resolve(virtualPath);
	std::error_code ec;
	return !path.empty() && std::filesystem::exists(path, ec);
}

std::optional<std::string> FileSystem::readText(std::string_view virtualPath) {
	const std::filesystem::path path = resolve(virtualPath);
	if (path.empty())
		return std::nullopt;

	std::ifstream file(path, std::ios::binary);
	if (!file)
		return std::nullopt;
	std::stringstream buffer;
	buffer << file.rdbuf();
	return buffer.str();
}
