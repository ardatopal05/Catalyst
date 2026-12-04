#include "EditorPreferences.h"
#include "Project/Project.h"
#include "Serialization/Yaml.h"

#include <Log.h>

#include <yaml-cpp/yaml.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <ctime>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	fs::path knownFolder(REFKNOWNFOLDERID id) {
		PWSTR path = nullptr;
		fs::path result;
		if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)))
			result = path;
		CoTaskMemFree(path);
		return result;
	}

	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.generic_u8string();
		return std::string(reinterpret_cast<const char*>(text.data()), text.size());
	}

	fs::path fromUtf8(const std::string& text) {
		return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
	}

	std::string now() {
		const std::time_t time = std::time(nullptr);
		std::tm local{};
		localtime_s(&local, &time);
		char buffer[32];
		std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &local);
		return buffer;
	}
}

fs::path EditorPreferences::getDirectory() {
	return knownFolder(FOLDERID_RoamingAppData) / "Catalyst";
}

EditorPreferences EditorPreferences::load() {
	EditorPreferences preferences;
	const std::optional<YAML::Node> root = Yaml::loadFile(getDirectory() / "EditorPreferences.yaml");
	if (!root || !root->IsMap())
		return preferences;
	Yaml::readKey(*root, "uiScale", preferences.uiScale);
	preferences.uiScale = std::clamp(preferences.uiScale, 0.75f, 2.0f);
	Yaml::readKey(*root, "clearConsoleOnPlay", preferences.clearConsoleOnPlay);
	Yaml::readKey(*root, "muteGameAudio", preferences.muteGameAudio);
	Yaml::readKey(*root, "externalEditor", preferences.externalEditor);
	if (const YAML::Node recent = (*root)["recentProjects"]; recent && recent.IsSequence()) {
		for (const YAML::Node& node : recent) {
			RecentProject project;
			std::string file;
			if (!Yaml::readKey(node, "file", file))
				continue;
			project.file = fromUtf8(file);
			Yaml::readKey(node, "name", project.name);
			Yaml::readKey(node, "lastOpened", project.lastOpened);
			preferences.recentProjects.push_back(std::move(project));
		}
	}
	return preferences;
}

void EditorPreferences::save() const {
	if (!persistent)
		return;
	YAML::Emitter out;
	out << YAML::Comment("Catalyst Editor tercihleri (kullanıcıya özel)");
	out << YAML::BeginMap;
	out << YAML::Key << "uiScale" << YAML::Value << uiScale;
	out << YAML::Key << "clearConsoleOnPlay" << YAML::Value << clearConsoleOnPlay;
	out << YAML::Key << "muteGameAudio" << YAML::Value << muteGameAudio;
	if (!externalEditor.empty())
		out << YAML::Key << "externalEditor" << YAML::Value << externalEditor;
	out << YAML::Key << "recentProjects" << YAML::Value << YAML::BeginSeq;
	for (const RecentProject& project : recentProjects) {
		out << YAML::BeginMap;
		out << YAML::Key << "file" << YAML::Value << YAML::DoubleQuoted << toUtf8(project.file);
		out << YAML::Key << "name" << YAML::Value << YAML::DoubleQuoted << project.name;
		out << YAML::Key << "lastOpened" << YAML::Value << YAML::DoubleQuoted << project.lastOpened;
		out << YAML::EndMap;
	}
	out << YAML::EndSeq << YAML::EndMap;
	std::error_code ec;
	fs::create_directories(getDirectory(), ec);
	Yaml::writeFile(getDirectory() / "EditorPreferences.yaml", out.c_str());
}

void EditorPreferences::addRecent(const Project& project) {
	removeRecent(project.getFilePath());
	recentProjects.insert(recentProjects.begin(), { project.getFilePath(), project.getSettings().name, now() });
	if (recentProjects.size() > 20)
		recentProjects.resize(20);
}

void EditorPreferences::removeRecent(const fs::path& file) {
	std::error_code ec;
	std::erase_if(recentProjects, [&](const RecentProject& project) {
		return project.file == file || fs::equivalent(project.file, file, ec);
	});
}

// --- Windows yardımcıları ---

namespace {
	// Windows'un dosya/klasör seçme penceresi. COM tek iş parçacıklı (STA) olmalı: motor ana thread'i başlarken öyle açar
	// (Platform/ComApartment). Çok iş parçacıklı (MTA) bir thread'de pencere açılmadan donar: o durumda açılmaz, boş döner.
	std::optional<fs::path> showOpenDialog(const wchar_t* title, const fs::path& start, bool folders, const wchar_t* filterName,
		const wchar_t* filterPattern) {
		const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		if (init == RPC_E_CHANGED_MODE) {
			CATALYST_ERROR("Seçme penceresi açılamadı: bu thread'de COM çok iş parçacıklı (MTA) açılmış.");
			return std::nullopt;
		}
		std::optional<fs::path> result;
		IFileOpenDialog* dialog = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog)))) {
			DWORD options = 0;
			dialog->GetOptions(&options);
			dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | (folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
			dialog->SetTitle(title);
			if (!folders && filterName && filterPattern) {
				const COMDLG_FILTERSPEC filter{ filterName, filterPattern };
				dialog->SetFileTypes(1, &filter);
			}
			IShellItem* folder = nullptr;
			if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
				dialog->SetFolder(folder);
				folder->Release();
			}
			if (SUCCEEDED(dialog->Show(GetActiveWindow()))) {
				IShellItem* item = nullptr;
				if (SUCCEEDED(dialog->GetResult(&item))) {
					PWSTR path = nullptr;
					if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
						result = fs::path(path);
					CoTaskMemFree(path);
					item->Release();
				}
			}
			dialog->Release();
		}
		if (SUCCEEDED(init))
			CoUninitialize();
		return result;
	}
}

std::optional<fs::path> Platform::pickFolder(const wchar_t* title, const fs::path& start) {
	return showOpenDialog(title, start, true, nullptr, nullptr);
}

std::optional<fs::path> Platform::pickFile(const wchar_t* title, const wchar_t* filterName, const wchar_t* filterPattern, const fs::path& start) {
	return showOpenDialog(title, start, false, filterName, filterPattern);
}

bool Platform::launchEditor(const fs::path& project, const std::string& extraArguments) {
	wchar_t executable[MAX_PATH];
	if (GetModuleFileNameW(nullptr, executable, MAX_PATH) == 0)
		return false;
	const std::wstring extra(extraArguments.begin(), extraArguments.end());
	std::wstring commandLine = L"\"" + std::wstring(executable) + L"\" --project \"" + project.wstring() + L"\"" + (extra.empty() ? L"" : L" " + extra);
	STARTUPINFOW startup{ sizeof(STARTUPINFOW) };
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(executable, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
		return false;
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return true;
}

fs::path Platform::getDocumentsDirectory() {
	return knownFolder(FOLDERID_Documents);
}
