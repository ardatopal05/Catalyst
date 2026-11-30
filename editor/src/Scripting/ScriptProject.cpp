#include "Scripting/ScriptProject.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}

	std::string lower(std::string text) {
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	}

	// Aynı metinden hep aynı GUID (proje adı değişmedikçe proje dosyaları kararlı kalsın).
	std::string makeGuid(std::string_view text) {
		const auto fnv = [&](uint64_t hash) {
			for (const char c : text) {
				hash ^= static_cast<unsigned char>(c);
				hash *= 0x100000001B3ull;
			}
			return hash;
		};
		const uint64_t a = fnv(0xCBF29CE484222325ull), b = fnv(0x84222325CBF29CE4ull);
		return std::format("{:08X}-{:04X}-{:04X}-{:04X}-{:012X}", static_cast<uint32_t>(a >> 32), static_cast<uint32_t>((a >> 16) & 0xFFFF),
			static_cast<uint32_t>(0x4000 | (a & 0x0FFF)), static_cast<uint32_t>(0x8000 | ((b >> 48) & 0x3FFF)), b & 0xFFFFFFFFFFFFull);
	}

	// MSBuild'de özel anlamı olan karakterler (%XX) ve XML.
	std::string escape(std::string_view text) {
		std::string result;
		for (const char c : text) {
			switch (c) {
			case '%': result += "%25"; break;
			case '$': result += "%24"; break;
			case '@': result += "%40"; break;
			case '\'': result += "%27"; break;
			case ';': result += "%3B"; break;
			case '?': result += "%3F"; break;
			case '*': result += "%2A"; break;
			case '&': result += "&amp;"; break;
			case '<': result += "&lt;"; break;
			case '>': result += "&gt;"; break;
			case '"': result += "&quot;"; break;
			default: result += c; break;
			}
		}
		return result;
	}

	// Windows yolu, proje dosyasının klasörüne göre (aynı sürücüdeyse) ya da mutlak.
	std::string projectPath(const fs::path& file, const fs::path& base) {
		std::error_code ec;
		fs::path relative = fs::relative(file, base, ec);
		const fs::path path = ec || relative.empty() ? file : relative;
		return toUtf8(path.lexically_normal().make_preferred());
	}

	bool writeIfChanged(const fs::path& path, const std::string& content, bool& changed, std::string* error) {
		{
			std::ifstream existing(path, std::ios::binary);
			if (existing) {
				const std::string current((std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
				if (current == content)
					return true;
			}
		}
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		if (!file) {
			if (error)
				*error = std::format("'{}' yazılamadı", toUtf8(path));
			return false;
		}
		file << content;
		changed = true;
		return true;
	}

	std::string crlf(const std::string& text) {
		std::string result;
		result.reserve(text.size() + text.size() / 16);
		for (const char c : text) {
			if (c == '\n')
				result += '\r';
			result += c;
		}
		return result;
	}

	constexpr const char* Configurations[] = { "Debug", "Release", "Dist" };
	constexpr const char* Bom = "\xEF\xBB\xBF";
}

fs::path ScriptProjectPaths::getSolutionFile() const {
	std::string name = projectName.empty() ? std::string("Oyun") : projectName;
	std::replace_if(name.begin(), name.end(), [](char c) { return std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos; }, '_');
	return buildDirectory / fs::path(std::u8string(name.begin(), name.end()) + u8".sln");
}

bool ScriptProject::isScriptFile(const fs::path& path) {
	const std::string extension = lower(path.extension().string());
	return extension == ".h" || extension == ".hpp" || extension == ".inl" || extension == ".cpp";
}

std::vector<fs::path> ScriptProject::collectScripts(const fs::path& directory) {
	std::vector<fs::path> scripts;
	std::error_code ec;
	for (auto it = fs::recursive_directory_iterator(directory, fs::directory_options::skip_permission_denied, ec);
		!ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
		if (it->is_regular_file(ec) && isScriptFile(it->path()))
			scripts.push_back(it->path().lexically_normal());
	}
	std::sort(scripts.begin(), scripts.end());
	return scripts;
}

bool ScriptProject::generate(const ScriptProjectPaths& paths, const std::vector<fs::path>& scripts, bool* changed, std::string* error) {
	bool anyChanged = false;
	std::error_code ec;
	fs::create_directories(paths.buildDirectory, ec);
	if (ec) {
		if (error)
			*error = std::format("'{}' oluşturulamadı: {}", toUtf8(paths.buildDirectory), ec.message());
		return false;
	}
	const std::string guid = makeGuid("GameModule:" + paths.projectName);
	std::string engineRoot = toUtf8(fs::path(paths.engineRoot).lexically_normal().make_preferred());
	if (!engineRoot.ends_with('\\'))
		engineRoot += '\\';
	std::string scriptsDirectory = toUtf8(fs::path(paths.scriptsDirectory).lexically_normal().make_preferred());
	while (scriptsDirectory.ends_with('\\'))
		scriptsDirectory.pop_back();	// komut satırında "...\" tırnağı kaçırır

	std::vector<std::string> headers, sources;
	std::set<std::string> folders;
	std::vector<std::pair<std::string, std::string>> filtered;	// yol, filtre
	for (const fs::path& script : scripts) {
		const std::string path = projectPath(script, paths.buildDirectory);
		(lower(script.extension().string()) == ".cpp" ? sources : headers).push_back(path);
		const fs::path relative = fs::relative(script.parent_path(), paths.scriptsDirectory, ec);
		std::string folder = ec || relative == "." ? std::string() : toUtf8(relative.lexically_normal().make_preferred());
		if (folder.starts_with(".."))
			folder.clear();
		for (fs::path partial; const fs::path& part : fs::path(std::u8string(folder.begin(), folder.end()))) {
			partial /= part;
			folders.insert(toUtf8(partial.make_preferred()));
		}
		filtered.emplace_back(path, folder);
	}

	// --- GameModule.vcxproj ---
	std::ostringstream project;
	project << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		<< "<!-- Catalyst editörü üretti; elle düzenlemeyin (script'ler eklenip silindikçe yeniden üretilir). Ayarlar motorun\n"
		<< "     build/Catalyst.GameModule.*.props dosyalarında. -->\n"
		<< "<Project DefaultTargets=\"Build\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n"
		<< "  <ItemGroup Label=\"ProjectConfigurations\">\n";
	for (const char* configuration : Configurations) {
		project << "    <ProjectConfiguration Include=\"" << configuration << "|x64\">\n"
			<< "      <Configuration>" << configuration << "</Configuration>\n"
			<< "      <Platform>x64</Platform>\n"
			<< "    </ProjectConfiguration>\n";
	}
	project << "  </ItemGroup>\n"
		<< "  <PropertyGroup Label=\"Globals\">\n"
		<< "    <VCProjectVersion>17.0</VCProjectVersion>\n"
		<< "    <Keyword>Win32Proj</Keyword>\n"
		<< "    <ProjectGuid>{" << guid << "}</ProjectGuid>\n"
		<< "    <RootNamespace>GameModule</RootNamespace>\n"
		<< "    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>\n"
		<< "    <CatalystRoot>" << escape(engineRoot) << "</CatalystRoot>\n"
		<< "    <CatalystScriptsDir>" << escape(scriptsDirectory) << "</CatalystScriptsDir>\n"
		<< "  </PropertyGroup>\n"
		<< "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n"
		<< "  <Import Project=\"$(CatalystRoot)build\\Catalyst.GameModule.Default.props\" />\n"
		<< "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n"
		<< "  <ImportGroup Label=\"PropertySheets\">\n"
		<< "    <Import Project=\"$(CatalystRoot)build\\Catalyst.GameModule.props\" />\n"
		<< "  </ImportGroup>\n";
	for (const auto& [tag, files] : { std::pair{ "ClInclude", &headers }, std::pair{ "ClCompile", &sources } }) {
		if (files->empty())
			continue;
		project << "  <ItemGroup>\n";
		for (const std::string& file : *files)
			project << "    <" << tag << " Include=\"" << escape(file) << "\" />\n";
		project << "  </ItemGroup>\n";
	}
	project << "  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n"
		<< "  <Import Project=\"$(CatalystRoot)build\\Catalyst.GameModule.targets\" />\n"
		<< "</Project>\n";
	if (!writeIfChanged(paths.getProjectFile(), Bom + crlf(project.str()), anyChanged, error))
		return false;

	// --- GameModule.vcxproj.filters (Solution Explorer'da klasörler) ---
	std::ostringstream filters;
	filters << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		<< "<Project ToolsVersion=\"4.0\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n";
	if (!folders.empty()) {
		filters << "  <ItemGroup>\n";
		for (const std::string& folder : folders) {
			filters << "    <Filter Include=\"" << escape(folder) << "\">\n"
				<< "      <UniqueIdentifier>{" << makeGuid("Filter:" + folder) << "}</UniqueIdentifier>\n"
				<< "    </Filter>\n";
		}
		filters << "  </ItemGroup>\n";
	}
	if (!filtered.empty()) {
		filters << "  <ItemGroup>\n";
		for (const auto& [file, folder] : filtered) {
			const char* tag = lower(fs::path(std::u8string(file.begin(), file.end())).extension().string()) == ".cpp" ? "ClCompile" : "ClInclude";
			if (folder.empty())
				filters << "    <" << tag << " Include=\"" << escape(file) << "\" />\n";
			else
				filters << "    <" << tag << " Include=\"" << escape(file) << "\">\n      <Filter>" << escape(folder) << "</Filter>\n    </" << tag << ">\n";
		}
		filters << "  </ItemGroup>\n";
	}
	filters << "</Project>\n";
	if (!writeIfChanged(fs::path(paths.getProjectFile()) += ".filters", Bom + crlf(filters.str()), anyChanged, error))
		return false;

	// --- <Proje>.sln ---
	std::ostringstream solution;
	solution << "\nMicrosoft Visual Studio Solution File, Format Version 12.00\n"
		<< "# Visual Studio Version 17\n"
		<< "VisualStudioVersion = 17.0.31903.59\n"
		<< "MinimumVisualStudioVersion = 10.0.40219.1\n"
		<< "Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \"GameModule\", \"GameModule.vcxproj\", \"{" << guid << "}\"\n"
		<< "EndProject\n"
		<< "Global\n"
		<< "\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\n";
	for (const char* configuration : Configurations)
		solution << "\t\t" << configuration << "|x64 = " << configuration << "|x64\n";
	solution << "\tEndGlobalSection\n"
		<< "\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\n";
	for (const char* configuration : Configurations) {
		solution << "\t\t{" << guid << "}." << configuration << "|x64.ActiveCfg = " << configuration << "|x64\n"
			<< "\t\t{" << guid << "}." << configuration << "|x64.Build.0 = " << configuration << "|x64\n";
	}
	solution << "\tEndGlobalSection\n"
		<< "\tGlobalSection(SolutionProperties) = preSolution\n"
		<< "\t\tHideSolutionNode = FALSE\n"
		<< "\tEndGlobalSection\n"
		<< "\tGlobalSection(ExtensibilityGlobals) = postSolution\n"
		<< "\t\tSolutionGuid = {" << makeGuid("Solution:" + paths.projectName) << "}\n"
		<< "\tEndGlobalSection\n"
		<< "EndGlobal\n";
	if (!writeIfChanged(paths.getSolutionFile(), Bom + crlf(solution.str()), anyChanged, error))
		return false;

	// --- GameModule.vcxproj.user: Visual Studio'da F5. Komut editörün kendisi ama --debug-play ile kısa ömürlü bir
	// başlatıcı olarak çalışır: projeyle açık editör varsa hata ayıklayıcıyı ona bağlar ve Play'e aldırır (yeni editör açılmaz),
	// yoksa editörü açar. Script'lerde durma noktaları çalışır (editör modülün kopyasını yükler; PDB'nin yolu DLL'de). Her
	// konfigürasyon kendi editörünü (aynı CRT) çalıştırır.
	std::ostringstream user;
	user << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		<< "<Project ToolsVersion=\"Current\" xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n";
	for (const char* configuration : Configurations) {
		const fs::path editor = fs::path(paths.engineRoot) / "bin" / configuration / "editor" / "CatalystEditor.exe";
		user << "  <PropertyGroup Condition=\"'$(Configuration)|$(Platform)'=='" << configuration << "|x64'\">\n"
			<< "    <LocalDebuggerCommand>" << escape(toUtf8(editor.lexically_normal().make_preferred())) << "</LocalDebuggerCommand>\n"
			<< "    <LocalDebuggerCommandArguments>" << escape("--project \"" + toUtf8(fs::path(paths.projectRoot).lexically_normal().make_preferred()) + "\" --debug-play")
			<< "</LocalDebuggerCommandArguments>\n"
			<< "    <LocalDebuggerWorkingDirectory>" << escape(toUtf8(fs::path(paths.projectRoot).lexically_normal().make_preferred())) << "</LocalDebuggerWorkingDirectory>\n"
			<< "    <DebuggerFlavor>WindowsLocalDebugger</DebuggerFlavor>\n"
			<< "  </PropertyGroup>\n";
	}
	user << "</Project>\n";
	if (!writeIfChanged(fs::path(paths.getProjectFile()) += ".user", Bom + crlf(user.str()), anyChanged, error))
		return false;

	if (changed)
		*changed = anyChanged;
	return true;
}

std::string ScriptProject::makeClassName(std::string_view fileStem) {
	std::string name;
	for (const char c : fileStem) {
		if (std::isalnum(static_cast<unsigned char>(c)) || c == '_')
			name += c;
	}
	if (name.empty())
		return "YeniScript";
	if (std::isdigit(static_cast<unsigned char>(name.front())))
		name.insert(name.begin(), '_');
	return name;
}

std::string ScriptProject::makeBehaviourTemplate(std::string_view className) {
	return std::format(
		"#pragma once\n"
		"#include <Catalyst/Script.h>\n"
		"using namespace Catalyst;\n"
		"\n"
		"class {0} : public Behaviour {{\n"
		"public:\n"
		"\t// Public alanlar Inspector'da görünür ve sahneyle birlikte kaydedilir.\n"
		"\tfloat speed = 1.0f;\n"
		"\n"
		"\t// Oyun başlarken, ilk onUpdate'ten önce bir kez.\n"
		"\tvoid onStart() override {{\n"
		"\t}}\n"
		"\n"
		"\t// Her frame. ts: bu frame'in süresi (saniye).\n"
		"\tvoid onUpdate(Timestep ts) override {{\n"
		"\t}}\n"
		"}};\n",
		className);
}
