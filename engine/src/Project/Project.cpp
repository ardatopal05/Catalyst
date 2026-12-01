#include "Project/Project.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"
#include "Serialization/Yaml.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <system_error>

using namespace Catalyst;

namespace {
	void setError(std::string* error, std::string message) {
		if (error)
			*error = std::move(message);
	}

	std::string toLower(std::string_view text) {
		std::string result(text);
		std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return result;
	}
}

std::optional<GraphicsAPI> Project::graphicsAPIFromString(std::string_view text) {
	const std::string lower = toLower(text);
	if (lower == "opengl" || lower == "gl")
		return GraphicsAPI::OpenGL;
	if (lower == "vulkan" || lower == "vk")
		return GraphicsAPI::Vulkan;
	if (lower == "direct3d12" || lower == "d3d12")
		return GraphicsAPI::Direct3D12;
	return std::nullopt;
}

std::optional<Project> Project::load(const std::filesystem::path& path, std::string* error) {
	std::error_code ec;
	std::filesystem::path file = path;
	if (std::filesystem::is_directory(path, ec)) {
		file.clear();
		for (const auto& entry : std::filesystem::directory_iterator(path, ec)) {
			if (entry.is_regular_file(ec) && entry.path().extension() == Extension) {
				if (!file.empty()) {
					setError(error, std::format("'{}' klasöründe birden fazla {} dosyası var", path.string(), Extension));
					return std::nullopt;
				}
				file = entry.path();
			}
		}
		if (file.empty()) {
			setError(error, std::format("'{}' bir Catalyst projesi değil ({} dosyası yok)", path.string(), Extension));
			return std::nullopt;
		}
	}
	const std::optional<YAML::Node> root = Yaml::loadFile(file, error);
	if (!root)
		return std::nullopt;
	if (!root->IsMap()) {
		setError(error, "proje dosyası bir YAML map'i değil");
		return std::nullopt;
	}
	int64_t version = 0;
	Yaml::readKey(*root, "formatVersion", version);
	if (version > FormatVersion) {
		setError(error, std::format("proje daha yeni bir sürümle kaydedilmiş ({} > {})", version, FormatVersion));
		return std::nullopt;
	}

	Project project;
	project.m_file = std::filesystem::absolute(file, ec).lexically_normal();
	project.m_root = project.m_file.parent_path();
	ProjectSettings& settings = project.m_settings;
	settings.name = PathText::toUtf8(file.stem());
	Yaml::readKey(*root, "name", settings.name);
	std::string text;
	if (Yaml::readKey(*root, "assets", text) && !text.empty())
		settings.assetsDirectory = PathText::fromUtf8(text);
	if (Yaml::readKey(*root, "scripts", text) && !text.empty())
		settings.scriptsDirectory = PathText::fromUtf8(text);
	Yaml::readKey(*root, "startScene", settings.startScene);
	if (Yaml::readKey(*root, "graphicsAPI", text)) {
		if (const std::optional<GraphicsAPI> api = graphicsAPIFromString(text))
			settings.graphicsAPI = *api;
		else
			CATALYST_CORE_WARN("Proje: bilinmeyen grafik API'si '{0}'; OpenGL kullanılıyor.", text);
	}
	return project;
}

std::optional<Project> Project::create(const std::filesystem::path& directory, std::string_view name, const std::filesystem::path& templateDirectory,
	std::string* error) {
	std::error_code ec;
	if (name.empty()) {
		setError(error, "proje adı boş");
		return std::nullopt;
	}
	if (std::filesystem::exists(directory, ec) && !std::filesystem::is_empty(directory, ec)) {
		setError(error, std::format("'{}' klasörü boş değil", directory.string()));
		return std::nullopt;
	}
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		setError(error, std::format("'{}' oluşturulamadı: {}", directory.string(), ec.message()));
		return std::nullopt;
	}

	Project project;
	project.m_root = std::filesystem::absolute(directory, ec).lexically_normal();
	project.m_file = project.m_root / (std::string(name) + std::string(Extension));
	project.m_settings.name = std::string(name);

	if (!templateDirectory.empty()) {
		// Şablonun ayarları (grafik API'si, başlangıç sahnesi) yeni projeye geçer; .cproject'in kendisi kopyalanmaz.
		if (const std::optional<Project> source = load(templateDirectory)) {
			project.m_settings = source->m_settings;
			project.m_settings.name = std::string(name);
		}
		for (const auto& entry : std::filesystem::directory_iterator(templateDirectory, ec)) {
			if (entry.path().extension() == Extension || entry.path().filename() == "Library")
				continue;
			std::filesystem::copy(entry.path(), project.m_root / entry.path().filename(),
				std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_existing, ec);
			if (ec) {
				setError(error, std::format("şablon kopyalanamadı ({}): {}", entry.path().string(), ec.message()));
				return std::nullopt;
			}
		}
	}
	std::filesystem::create_directories(project.getAssetsDirectory(), ec);
	if (!project.save(error))
		return std::nullopt;
	return project;
}

bool Project::save(std::string* error) const {
	YAML::Emitter out;
	out << YAML::Comment("Catalyst projesi");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << FormatVersion;
	out << YAML::Key << "name" << YAML::Value << YAML::DoubleQuoted << m_settings.name;
	out << YAML::Key << "assets" << YAML::Value << YAML::DoubleQuoted << PathText::toGenericUtf8(m_settings.assetsDirectory);
	if (!m_settings.scriptsDirectory.empty())
		out << YAML::Key << "scripts" << YAML::Value << YAML::DoubleQuoted << PathText::toGenericUtf8(m_settings.scriptsDirectory);
	out << YAML::Key << "startScene" << YAML::Value;
	Yaml::write(out, m_settings.startScene);
	out << YAML::Key << "graphicsAPI" << YAML::Value << toString(m_settings.graphicsAPI);
	out << YAML::EndMap;
	return Yaml::writeFile(m_file, out.c_str(), error);
}
