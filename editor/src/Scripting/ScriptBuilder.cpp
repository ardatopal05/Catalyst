#include "Scripting/ScriptBuilder.h"

#include <cstdlib>
#include <format>
#include <mutex>
#include <regex>
#include <set>
#include <tuple>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}

	fs::path fromUtf8(std::string_view text) {
		return fs::path(std::u8string(text.begin(), text.end()));
	}

	std::string trim(std::string_view text) {
		const size_t begin = text.find_first_not_of(" \t\r\n");
		if (begin == std::string_view::npos)
			return {};
		const size_t end = text.find_last_not_of(" \t\r\n");
		return std::string(text.substr(begin, end - begin + 1));
	}

	std::optional<fs::path> findMSBuildWith(const std::vector<std::string>& selection) {
		std::vector<std::string> arguments = selection;
		for (const char* argument : { "-products", "*", "-requires", "Microsoft.Component.MSBuild", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
				"-utf8", "-find", "MSBuild\\**\\Bin\\MSBuild.exe" })
			arguments.emplace_back(argument);
		const std::optional<std::string> output = ScriptBuilder::runVswhere(arguments);
		if (!output)
			return std::nullopt;
		// İlk satır (birden fazla kurulum/sürüm olabilir).
		const std::string first = trim(output->substr(0, output->find('\n')));
		std::error_code ec;
		if (first.empty() || !fs::exists(fromUtf8(first), ec))
			return std::nullopt;
		return fromUtf8(first);
	}
}

std::optional<std::string> ScriptBuilder::runVswhere(const std::vector<std::string>& arguments) {
	fs::path programFiles = "C:\\Program Files (x86)";
	char* value = nullptr;
	size_t length = 0;
	if (_dupenv_s(&value, &length, "ProgramFiles(x86)") == 0 && value) {
		programFiles = value;
		std::free(value);
	}
	const fs::path vswhere = programFiles / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
	std::error_code ec;
	if (!fs::exists(vswhere, ec))
		return std::nullopt;
	ChildProcess::Options options;
	options.executable = vswhere;
	options.arguments = arguments;
	const std::optional<ChildProcess::Result> result = ChildProcess::run(options, std::chrono::seconds(30));
	if (!result || result->exitCode != 0)
		return std::nullopt;
	return result->output;
}

std::optional<fs::path> ScriptBuilder::findMSBuild(std::string* error) {
	static std::mutex mutex;
	static std::optional<std::optional<fs::path>> cached;
	std::lock_guard lock(mutex);
	if (!cached) {
		// Önce motorun araç takımının (v143) geldiği Visual Studio 2022, yoksa en yenisi.
		std::optional<fs::path> found = findMSBuildWith({ "-version", "[17.0,18.0)", "-latest" });
		if (!found)
			found = findMSBuildWith({ "-latest", "-prerelease" });
		cached = found;
	}
	if (!*cached && error) {
		*error = "Script'leri derlemek için Visual Studio 2022 (\"C++ ile masaüstü geliştirme\" iş yükü) ya da \"Build Tools for Visual Studio\" "
			"gerekiyor; bulunamadı. Kurduktan sonra editörü yeniden açın.";
	}
	return *cached;
}

bool ScriptBuilder::start(const ScriptProjectPaths& paths, std::string* error) {
	if (m_process) {
		if (error)
			*error = "derleme zaten sürüyor";
		return false;
	}
	const std::optional<fs::path> msbuild = findMSBuild(error);
	if (!msbuild)
		return false;
	ChildProcess::Options options;
	options.executable = *msbuild;
	options.workingDirectory = paths.buildDirectory;
	options.arguments = {
		toUtf8(paths.getProjectFile()),
		"-nologo",
		"-verbosity:minimal",
		"-nodeReuse:false",	// arkada MSBuild düğümü kalmasın (dosya kilitleri, Job'un kapanması)
		"-maxCpuCount",
		"-p:Configuration=" + paths.configuration,
		"-p:Platform=x64",
		"-clp:NoSummary;ForceNoAlign;DisableConsoleColor",
	};
	options.environment = { { "MSBUILDDISABLENODEREUSE", "1" } };
	auto process = std::make_unique<ChildProcess>();
	if (!process->start(options, error))
		return false;
	m_process = std::move(process);
	m_started = std::chrono::steady_clock::now();
	return true;
}

std::optional<ScriptBuilder::Result> ScriptBuilder::poll() {
	if (!m_process || m_process->isRunning())
		return std::nullopt;
	m_process->wait(std::chrono::seconds(10));
	Result result;
	result.exitCode = m_process->getExitCode();
	result.output = m_process->getOutput();
	result.diagnostics = parseOutput(result.output);
	result.success = result.exitCode == 0;
	result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();
	m_process.reset();
	return result;
}

void ScriptBuilder::cancel() {
	if (m_process)
		m_process->kill();
	m_process.reset();
}

std::vector<ScriptDiagnostic> ScriptBuilder::parseOutput(std::string_view output) {
	// dosya(satır[,sütun]): error C2065: mesaj [proje.vcxproj]
	static const std::regex located(R"(^\s*(.+?)\((\d+)(?:,(\d+))?(?:,\d+,\d+)?\)\s*:\s*(fatal error|error|warning)\s+([A-Za-z]+\d+)\s*:\s*(.*)$)");
	// kaynak : error LNK2019: mesaj (linker, MSBuild)
	static const std::regex general(R"(^\s*(.+?)\s*:\s*(fatal error|error|warning)\s+([A-Za-z]+\d+)\s*:\s*(.*)$)");
	static const std::regex projectSuffix(R"(\s+\[[^\[\]]+\.vcxproj\]\s*$)");

	std::vector<ScriptDiagnostic> diagnostics;
	std::set<std::tuple<std::string, int, int, std::string, std::string>> seen;
	size_t start = 0;
	while (start < output.size()) {
		size_t end = output.find('\n', start);
		if (end == std::string_view::npos)
			end = output.size();
		std::string line(output.substr(start, end - start));
		start = end + 1;
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		std::smatch match;
		ScriptDiagnostic diagnostic;
		std::string file;
		if (std::regex_match(line, match, located)) {
			file = trim(match[1].str());
			diagnostic.line = std::stoi(match[2].str());
			diagnostic.column = match[3].matched ? std::stoi(match[3].str()) : 0;
			diagnostic.severity = match[4].str() == "warning" ? ScriptDiagnostic::Severity::Warning : ScriptDiagnostic::Severity::Error;
			diagnostic.code = match[5].str();
			diagnostic.message = match[6].str();
		}
		else if (std::regex_match(line, match, general)) {
			diagnostic.severity = match[2].str() == "warning" ? ScriptDiagnostic::Severity::Warning : ScriptDiagnostic::Severity::Error;
			diagnostic.code = match[3].str();
			diagnostic.message = match[4].str();
		}
		else {
			continue;
		}
		diagnostic.message = trim(std::regex_replace(diagnostic.message, projectSuffix, ""));
		if (!file.empty())
			diagnostic.file = fromUtf8(file);
		if (!seen.emplace(file, diagnostic.line, diagnostic.column, diagnostic.code, diagnostic.message).second)
			continue;
		diagnostics.push_back(std::move(diagnostic));
	}
	return diagnostics;
}
