#include "Core/FileSystem/FileSystem.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"
#include "Platform/SharedLibrary.h"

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

	// "engine/assets" klasörünü dir'den başlayıp yukarı doğru arar.
	std::filesystem::path searchUpward(std::filesystem::path dir) {
		for (int i = 0; i < 6 && !dir.empty(); ++i) {
			std::error_code ec;
			std::filesystem::path candidate = dir / "engine" / "assets";
			if (std::filesystem::is_directory(candidate, ec))
				return candidate;
			if (dir == dir.parent_path())
				break;
			dir = dir.parent_path();
		}
		return {};
	}

	// Motorun asset klasörünü bulur: önce motorun DLL'inin bulunduğu klasörden yukarı doğru (repo'da bin/<konfigürasyon>/<proje>/,
	// dağıtılan editörde paketin içi; klasör taşınsa da bulunur), sonra derleme sırasında gömülen yol, sonra çalışma dizini.
	std::filesystem::path findEngineAssetRoot() {
		const void* engineCode = reinterpret_cast<const void*>(&findEngineAssetRoot);
		if (std::filesystem::path found = searchUpward(Platform::getModulePath(Platform::getModuleOfAddress(engineCode)).parent_path()); !found.empty())
			return found;
#ifdef CATALYST_ENGINE_ASSET_DIR
		std::filesystem::path fromDefine = CATALYST_ENGINE_ASSET_DIR;
		std::error_code ec;
		if (std::filesystem::is_directory(fromDefine, ec))
			return fromDefine;
#endif
		if (std::filesystem::path found = searchUpward(std::filesystem::current_path()); !found.empty())
			return found;

		CATALYST_CORE_ERROR("Motorun asset klasörü (engine/assets) bulunamadı: editörün klasörüyle birlikte taşınmalı.");
		return std::filesystem::path("engine/assets");
	}
}

void FileSystem::init(const std::filesystem::path& projectRoot) {
	const std::filesystem::path engineRoot = findEngineAssetRoot();
	CATALYST_CORE_INFO("FileSystem: motorun asset'leri {0}", PathText::toUtf8(std::filesystem::absolute(engineRoot).lexically_normal()));
	mount(EngineScheme, engineRoot);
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
