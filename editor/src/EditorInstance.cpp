#include "EditorInstance.h"
#include "Scripting/ExternalEditor.h"
#include "Scripting/ScriptProject.h"

#include "Platform/ChildProcess.h"
#include "Project/Project.h"

#ifndef WIN32_LEAN_AND_MEAN
	#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
	#define NOMINMAX
#endif
#include <windows.h>

#include <cwchar>
#include <format>
#include <string>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	// "Local\Catalyst.Editor.<proje yolunun özeti>": aynı oturumdaki süreçler görür.
	std::wstring objectName(const fs::path& projectRoot, const wchar_t* suffix) {
		std::error_code ec;
		std::wstring path = fs::absolute(projectRoot, ec).lexically_normal().wstring();
		while (!path.empty() && (path.back() == L'\\' || path.back() == L'/'))
			path.pop_back();
		if (!path.empty())
			CharLowerBuffW(path.data(), static_cast<DWORD>(path.size()));
		uint64_t hash = 0xCBF29CE484222325ull;
		for (const wchar_t c : path) {
			hash ^= static_cast<uint64_t>(c);
			hash *= 0x100000001B3ull;
		}
		wchar_t buffer[96];
		std::swprintf(buffer, std::size(buffer), L"Local\\Catalyst.Editor.%016llX.%ls", static_cast<unsigned long long>(hash), suffix);
		return buffer;
	}

	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}

	// Visual Studio'nun Çıktı penceresine (hata ayıklanırken).
	void trace(const std::string& message) {
		const std::wstring wide = fs::path(std::u8string(message.begin(), message.end())).wstring();
		OutputDebugStringW((L"Catalyst: " + wide + L"\n").c_str());
	}
}

EditorInstance::EditorInstance(const fs::path& projectRoot) {
	m_event = CreateEventW(nullptr, FALSE, FALSE, objectName(projectRoot, L"Play").c_str());	// otomatik sıfırlanan
	m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(uint32_t), objectName(projectRoot, L"Process").c_str());
	if (m_mapping) {
		m_view = MapViewOfFile(m_mapping, FILE_MAP_WRITE, 0, 0, sizeof(uint32_t));
		if (m_view)
			*static_cast<volatile uint32_t*>(m_view) = static_cast<uint32_t>(GetCurrentProcessId());
	}
}

EditorInstance::~EditorInstance() {
	if (m_view)
		UnmapViewOfFile(m_view);
	for (void* handle : { m_mapping, m_event }) {
		if (handle)
			CloseHandle(handle);
	}
}

bool EditorInstance::takePlayRequest() {
	return m_event && WaitForSingleObject(m_event, 0) == WAIT_OBJECT_0;
}

uint32_t EditorInstance::findRunning(const fs::path& projectRoot) {
	HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, objectName(projectRoot, L"Process").c_str());
	if (!mapping)
		return 0;
	uint32_t processId = 0;
	if (const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(uint32_t))) {
		processId = *static_cast<const volatile uint32_t*>(view);
		UnmapViewOfFile(view);
	}
	CloseHandle(mapping);
	// Süreç hâlâ çalışıyor mu (nesneyi açık tutan başka bir süreç kalmış olabilir)?
	HANDLE process = processId ? OpenProcess(SYNCHRONIZE, FALSE, processId) : nullptr;
	const bool alive = process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
	if (process)
		CloseHandle(process);
	return alive ? processId : 0;
}

bool EditorInstance::requestPlay(const fs::path& projectRoot) {
	HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, objectName(projectRoot, L"Play").c_str());
	if (!event)
		return false;
	const bool signaled = SetEvent(event) != FALSE;
	CloseHandle(event);
	return signaled;
}

int DebugLauncher::run(const fs::path& projectPath) {
	std::string error;
	const std::optional<Project> project = Project::load(projectPath, &error);
	if (!project) {
		trace(std::format("proje açılamadı ({}): {}", toUtf8(projectPath), error));
		return 1;
	}
	const fs::path root = project->getRoot();
	uint32_t processId = EditorInstance::findRunning(root);
	const bool running = processId != 0;
	if (!running) {
		// Açık editör yok: bu projeyle açılır ve script'ler yüklenince Play'e girer.
		wchar_t executable[MAX_PATH];
		const DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
		const std::string arguments = "--project " + ChildProcess::quoteArgument(toUtf8(root)) + " --play";
		if (length == 0 || !ChildProcess::launchDetached(fs::path(std::wstring(executable, length)), arguments, root, &error, &processId)) {
			trace(std::format("editör başlatılamadı: {}", error));
			return 1;
		}
		trace(std::format("editör açılıyor: {}", project->getSettings().name));
	}
	// F5 (hata ayıklayarak): Visual Studio'nun hata ayıklayıcısı editöre bağlanır; bu süreç çıkınca oturum editörle sürer.
	// Ctrl+F5 (hata ayıklamadan): yalnızca Play.
	if (IsDebuggerPresent()) {
		ScriptProjectPaths paths;
		paths.buildDirectory = project->getLibraryDirectory() / "ScriptBuild";
		paths.projectName = project->getSettings().name;
		if (ExternalEditor::attachDebugger(paths.getSolutionFile(), processId, &error))
			trace(std::format("hata ayıklayıcı editöre bağlandı (süreç {})", processId));
		else
			trace(std::format("hata ayıklayıcı editöre bağlanamadı: {}", error));
	}
	if (running) {
		AllowSetForegroundWindow(processId);	// Visual Studio'nun başlattığı süreç izin verebilir: editör öne gelir
		if (EditorInstance::requestPlay(root))
			trace("açık editör Play'e geçiyor");
		else
			trace("açık editöre ulaşılamadı");
	}
	return 0;
}
