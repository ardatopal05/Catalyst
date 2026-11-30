#include "Scripting/ExternalEditor.h"
#include "Scripting/ScriptBuilder.h"

#include <Catalyst.h>
#include "Platform/ChildProcess.h"

#ifndef WIN32_LEAN_AND_MEAN
	#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
	#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shellapi.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <vector>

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

	// --- Visual Studio otomasyonu (COM, DTE) ---
	// Çalışan her Visual Studio kendini COM'un çalışan nesneler tablosuna "!VisualStudio.DTE.<sürüm>:<süreç>" adıyla
	// yazar. Açık çözümü bizimki olanı bulup dosyayı ona açtırırız (Unity'nin Visual Studio araçları da böyle yapar).

	bool isRetryable(HRESULT result) {
		return result == RPC_E_CALL_REJECTED || result == RPC_E_SERVERCALL_RETRYLATER;
	}

	// IDispatch üzerinden çağrı. Visual Studio meşgulken (ör. açık bir pencere, çözüm yükleniyor) çağrıyı reddeder:
	// bir süre tekrar denenir. args doğal sırada.
	HRESULT invoke(IDispatch* object, const wchar_t* name, WORD flags, VARIANT* result, std::vector<VARIANT> args) {
		if (!object)
			return E_POINTER;
		DISPID id = 0;
		LPOLESTR names[] = { const_cast<LPOLESTR>(name) };
		HRESULT hr = E_FAIL;
		for (int attempt = 0; attempt < 100; ++attempt) {
			hr = object->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &id);
			if (!isRetryable(hr))
				break;
			Sleep(100);
		}
		if (FAILED(hr))
			return hr;
		std::reverse(args.begin(), args.end());	// IDispatch argümanları sondan başa ister
		DISPPARAMS parameters{ args.empty() ? nullptr : args.data(), nullptr, static_cast<UINT>(args.size()), 0 };
		for (int attempt = 0; attempt < 100; ++attempt) {
			if (result)
				VariantInit(result);
			hr = object->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &parameters, result, nullptr, nullptr);
			if (!isRetryable(hr))
				break;
			Sleep(100);
		}
		return hr;
	}

	class Dispatch {
	public:
		Dispatch() = default;
		explicit Dispatch(IDispatch* pointer) : m_pointer(pointer) {}
		~Dispatch() {
			if (m_pointer)
				m_pointer->Release();
		}
		Dispatch(Dispatch&& other) noexcept : m_pointer(std::exchange(other.m_pointer, nullptr)) {}
		Dispatch& operator=(Dispatch&& other) noexcept {
			std::swap(m_pointer, other.m_pointer);
			return *this;
		}
		Dispatch(const Dispatch&) = delete;
		Dispatch& operator=(const Dispatch&) = delete;
		IDispatch* get() const { return m_pointer; }
		IDispatch** put() { return &m_pointer; }
		explicit operator bool() const { return m_pointer != nullptr; }
	private:
		IDispatch* m_pointer = nullptr;
	};

	Dispatch getObject(IDispatch* object, const wchar_t* name) {
		VARIANT value;
		if (FAILED(invoke(object, name, DISPATCH_PROPERTYGET, &value, {})) || value.vt != VT_DISPATCH) {
			VariantClear(&value);
			return {};
		}
		return Dispatch(value.pdispVal);	// sahipliği alır
	}

	std::wstring getString(IDispatch* object, const wchar_t* name) {
		VARIANT value;
		std::wstring text;
		if (SUCCEEDED(invoke(object, name, DISPATCH_PROPERTYGET, &value, {})) && value.vt == VT_BSTR && value.bstrVal)
			text = value.bstrVal;
		VariantClear(&value);
		return text;
	}

	VARIANT makeString(const std::wstring& text) {
		VARIANT value;
		VariantInit(&value);
		value.vt = VT_BSTR;
		value.bstrVal = SysAllocString(text.c_str());
		return value;
	}

	VARIANT makeInt(int number) {
		VARIANT value;
		VariantInit(&value);
		value.vt = VT_I4;
		value.lVal = number;
		return value;
	}

	VARIANT makeBool(bool flag) {
		VARIANT value;
		VariantInit(&value);
		value.vt = VT_BOOL;
		value.boolVal = flag ? VARIANT_TRUE : VARIANT_FALSE;
		return value;
	}

	struct VisualStudioInstance {
		Dispatch dte;
		DWORD processId = 0;
	};

	// Çözümü solution olan Visual Studio (yoksa nullopt).
	std::optional<VisualStudioInstance> findVisualStudio(const fs::path& solution) {
		IRunningObjectTable* table = nullptr;
		if (FAILED(GetRunningObjectTable(0, &table)) || !table)
			return std::nullopt;
		IEnumMoniker* monikers = nullptr;
		if (FAILED(table->EnumRunning(&monikers)) || !monikers) {
			table->Release();
			return std::nullopt;
		}
		std::optional<VisualStudioInstance> found;
		IMoniker* moniker = nullptr;
		while (!found && monikers->Next(1, &moniker, nullptr) == S_OK) {
			IBindCtx* context = nullptr;
			LPOLESTR displayName = nullptr;
			if (SUCCEEDED(CreateBindCtx(0, &context)) && SUCCEEDED(moniker->GetDisplayName(context, nullptr, &displayName))) {
				const std::wstring name(displayName);
				CoTaskMemFree(displayName);
				IUnknown* unknown = nullptr;
				if (name.starts_with(L"!VisualStudio.DTE.") && SUCCEEDED(table->GetObject(moniker, &unknown)) && unknown) {
					Dispatch dte;
					unknown->QueryInterface(IID_PPV_ARGS(dte.put()));
					unknown->Release();
					const Dispatch solutionObject = getObject(dte.get(), L"Solution");
					const std::wstring fullName = solutionObject ? getString(solutionObject.get(), L"FullName") : std::wstring();
					std::error_code ec;
					if (!fullName.empty() && fs::equivalent(fs::path(fullName), solution, ec)) {
						VisualStudioInstance instance;
						instance.dte = std::move(dte);
						const size_t colon = name.rfind(L':');
						if (colon != std::wstring::npos)
							instance.processId = static_cast<DWORD>(std::wcstoul(name.c_str() + colon + 1, nullptr, 10));
						found = std::move(instance);
					}
				}
			}
			if (context)
				context->Release();
			moniker->Release();
		}
		monikers->Release();
		table->Release();
		return found;
	}

	std::optional<fs::path> findCode() {
		wchar_t buffer[MAX_PATH];
		if (SearchPathW(nullptr, L"code.cmd", nullptr, MAX_PATH, buffer, nullptr) > 0)
			return fs::path(buffer);
		std::vector<fs::path> candidates;
		for (const char* variable : { "LOCALAPPDATA", "ProgramFiles" }) {
			char* value = nullptr;
			size_t length = 0;
			if (_dupenv_s(&value, &length, variable) == 0 && value) {
				candidates.push_back(fs::path(value) / (std::string_view(variable) == "LOCALAPPDATA" ? "Programs/Microsoft VS Code/bin/code.cmd" : "Microsoft VS Code/bin/code.cmd"));
				std::free(value);
			}
		}
		std::error_code ec;
		for (const fs::path& candidate : candidates) {
			if (fs::exists(candidate, ec))
				return candidate.lexically_normal();
		}
		return std::nullopt;
	}

	std::optional<fs::path> findDevenv() {
		for (const std::vector<std::string>& selection : { std::vector<std::string>{ "-version", "[17.0,18.0)", "-latest" }, std::vector<std::string>{ "-latest", "-prerelease" } }) {
			std::vector<std::string> arguments = selection;
			for (const char* argument : { "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "productPath", "-utf8" })
				arguments.emplace_back(argument);
			if (const std::optional<std::string> output = ScriptBuilder::runVswhere(arguments)) {
				std::string first = output->substr(0, output->find('\n'));
				while (!first.empty() && (first.back() == '\r' || first.back() == ' '))
					first.pop_back();
				std::error_code ec;
				if (!first.empty() && fs::exists(fromUtf8(first), ec))
					return fromUtf8(first);
			}
		}
		return std::nullopt;
	}

	void shellOpen(const fs::path& path) {
		ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}
}

ExternalEditor::ExternalEditor(ScriptProjectPaths paths) : m_paths(std::move(paths)) {
	m_thread = std::thread([this] { run(); });
}

ExternalEditor::~ExternalEditor() {
	{
		std::lock_guard lock(m_mutex);
		m_stop = true;
	}
	m_wake.notify_all();
	if (m_thread.joinable())
		m_thread.join();
}

const char* ExternalEditor::getName(ExternalEditorKind kind) {
	switch (kind) {
	case ExternalEditorKind::VisualStudio: return "Visual Studio";
	case ExternalEditorKind::VisualStudioCode: return "Visual Studio Code";
	default: return "Sistemin varsayılanı";
	}
}

std::string_view ExternalEditor::toString(ExternalEditorKind kind) {
	switch (kind) {
	case ExternalEditorKind::VisualStudio: return "VisualStudio";
	case ExternalEditorKind::VisualStudioCode: return "VisualStudioCode";
	default: return "System";
	}
}

std::optional<ExternalEditorKind> ExternalEditor::fromString(std::string_view text) {
	for (const ExternalEditorKind kind : { ExternalEditorKind::VisualStudio, ExternalEditorKind::VisualStudioCode, ExternalEditorKind::System }) {
		if (text == toString(kind))
			return kind;
	}
	return std::nullopt;
}

std::optional<fs::path> ExternalEditor::find(ExternalEditorKind kind) {
	static std::mutex mutex;
	static std::map<ExternalEditorKind, std::optional<fs::path>> cache;
	std::lock_guard lock(mutex);
	if (const auto it = cache.find(kind); it != cache.end())
		return it->second;
	std::optional<fs::path> result;
	switch (kind) {
	case ExternalEditorKind::VisualStudio: result = findDevenv(); break;
	case ExternalEditorKind::VisualStudioCode: result = findCode(); break;
	default: result = fs::path(); break;
	}
	cache[kind] = result;
	return result;
}

ExternalEditorKind ExternalEditor::getDefault() {
	if (find(ExternalEditorKind::VisualStudio))
		return ExternalEditorKind::VisualStudio;
	if (find(ExternalEditorKind::VisualStudioCode))
		return ExternalEditorKind::VisualStudioCode;
	return ExternalEditorKind::System;
}

void ExternalEditor::openFile(ExternalEditorKind kind, const fs::path& file, int line, int column) {
	switch (kind) {
	case ExternalEditorKind::VisualStudio:
		post([this, file, line, column] { openInVisualStudio(file, line, column); });
		break;
	case ExternalEditorKind::VisualStudioCode:
		post([this, file, line, column] { openInCode(file, line, column); });
		break;
	default:
		shellOpen(file);
		break;
	}
}

void ExternalEditor::openProject(ExternalEditorKind kind) {
	switch (kind) {
	case ExternalEditorKind::VisualStudio:
		post([this] { openInVisualStudio({}, 0, 0); });
		break;
	case ExternalEditorKind::VisualStudioCode:
		post([this] { openInCode({}, 0, 0); });
		break;
	default:
		shellOpen(m_paths.scriptsDirectory);
		break;
	}
}

bool ExternalEditor::attachDebugger(const fs::path& solution, uint32_t processId, std::string* error) {
	const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	bool attached = false;
	std::string failure = "çözümü açık bir Visual Studio bulunamadı";
	if (std::optional<VisualStudioInstance> instance = findVisualStudio(solution)) {
		failure = "süreç Visual Studio'nun listesinde yok";
		const Dispatch debugger = getObject(instance->dte.get(), L"Debugger");
		const Dispatch processes = debugger ? getObject(debugger.get(), L"LocalProcesses") : Dispatch();
		VARIANT count;
		if (processes && SUCCEEDED(invoke(processes.get(), L"Count", DISPATCH_PROPERTYGET, &count, {})) && count.vt == VT_I4) {
			for (long i = 1; i <= count.lVal && !attached; ++i) {
				VARIANT item;
				if (FAILED(invoke(processes.get(), L"Item", DISPATCH_METHOD | DISPATCH_PROPERTYGET, &item, { makeInt(static_cast<int>(i)) })) || item.vt != VT_DISPATCH) {
					VariantClear(&item);
					continue;
				}
				const Dispatch process(item.pdispVal);
				VARIANT id;
				const bool match = SUCCEEDED(invoke(process.get(), L"ProcessID", DISPATCH_PROPERTYGET, &id, {})) && id.vt == VT_I4
					&& static_cast<uint32_t>(id.lVal) == processId;
				VariantClear(&id);
				if (!match)
					continue;
				const HRESULT result = invoke(process.get(), L"Attach", DISPATCH_METHOD, nullptr, {});
				attached = SUCCEEDED(result);
				if (!attached)
					failure = std::format("Attach başarısız ({:08X})", static_cast<uint32_t>(result));
				break;
			}
		}
		VariantClear(&count);
	}
	if (SUCCEEDED(com))
		CoUninitialize();
	if (!attached && error)
		*error = failure;
	return attached;
}

std::optional<SourceLocation> ExternalEditor::parseLocation(std::string_view message, const fs::path& base) {
	static const std::regex pattern(R"(^\s*([^:(]?[^(]*?)\((\d+)(?:,(\d+))?\)\s*:)");
	std::match_results<std::string_view::const_iterator> match;
	if (!std::regex_search(message.begin(), message.end(), match, pattern))
		return std::nullopt;
	SourceLocation location;
	location.file = fromUtf8(match[1].str());
	if (location.file.empty())
		return std::nullopt;
	if (location.file.is_relative())
		location.file = base / location.file;
	location.file = location.file.lexically_normal();
	location.line = std::stoi(match[2].str());
	location.column = match[3].matched ? std::stoi(match[3].str()) : 0;
	return location;
}

void ExternalEditor::post(std::function<void()> job) {
	++m_active;
	{
		std::lock_guard lock(m_mutex);
		m_jobs.push_back(std::move(job));
	}
	m_wake.notify_one();
}

void ExternalEditor::run() {
	// Visual Studio'yla konuşan COM nesneleri bu thread'de (kendi tek-thread'li dairesi).
	const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	for (;;) {
		std::function<void()> job;
		{
			std::unique_lock lock(m_mutex);
			m_wake.wait(lock, [&] { return m_stop || !m_jobs.empty(); });
			if (m_stop)
				break;
			job = std::move(m_jobs.front());
			m_jobs.pop_front();
		}
		job();
		--m_active;
	}
	if (SUCCEEDED(com))
		CoUninitialize();
}

void ExternalEditor::openInVisualStudio(const fs::path& file, int line, int column) {
	const fs::path solution = m_paths.getSolutionFile();
	std::optional<VisualStudioInstance> instance = findVisualStudio(solution);
	if (!instance) {
		const std::optional<fs::path> devenv = find(ExternalEditorKind::VisualStudio);
		if (!devenv) {
			CATALYST_ERROR("Visual Studio bulunamadı. Tercihler'den başka bir düzenleyici seçin.");
			return;
		}
		std::string error;
		if (!ChildProcess::launchDetached(*devenv, ChildProcess::quoteArgument(toUtf8(solution)), m_paths.buildDirectory, &error)) {
			CATALYST_ERROR("Visual Studio başlatılamadı: {0}", error);
			return;
		}
		CATALYST_INFO("Visual Studio açılıyor: {0}", toUtf8(solution.filename()));
		// Çözüm yüklenince kendini tabloya yazar (en çok 2 dakika beklenir).
		for (int i = 0; i < 240 && !instance; ++i) {
			{
				std::unique_lock lock(m_mutex);
				if (m_wake.wait_for(lock, std::chrono::milliseconds(500), [&] { return m_stop; }))
					return;
			}
			instance = findVisualStudio(solution);
		}
		if (!instance) {
			CATALYST_WARN("Visual Studio'nun çözümü açması beklenemedi; dosyayı oradan açabilirsiniz.");
			return;
		}
	}
	IDispatch* dte = instance->dte.get();
	if (!file.empty()) {
		const Dispatch operations = getObject(dte, L"ItemOperations");
		VARIANT path = makeString(file.wstring());
		VARIANT result;
		const HRESULT opened = invoke(operations.get(), L"OpenFile", DISPATCH_METHOD, &result, { path });
		VariantClear(&path);
		VariantClear(&result);
		if (FAILED(opened)) {
			CATALYST_ERROR("Visual Studio dosyayı açamadı ({0:08X}): {1}", static_cast<uint32_t>(opened), toUtf8(file));
		}
		else if (line > 0) {
			const Dispatch document = getObject(dte, L"ActiveDocument");
			const Dispatch selection = document ? getObject(document.get(), L"Selection") : Dispatch();
			if (column > 0)
				invoke(selection.get(), L"MoveToLineAndOffset", DISPATCH_METHOD, nullptr, { makeInt(line), makeInt(column) });
			else
				invoke(selection.get(), L"GotoLine", DISPATCH_METHOD, nullptr, { makeInt(line), makeBool(false) });
		}
	}
	// Öne getir: editör öndeyken Visual Studio'ya izin verir.
	if (instance->processId)
		AllowSetForegroundWindow(instance->processId);
	const Dispatch window = getObject(dte, L"MainWindow");
	invoke(window.get(), L"Activate", DISPATCH_METHOD, nullptr, {});
}

void ExternalEditor::openInCode(const fs::path& file, int line, int column) {
	const std::optional<fs::path> code = find(ExternalEditorKind::VisualStudioCode);
	if (!code) {
		CATALYST_ERROR("Visual Studio Code bulunamadı. Tercihler'den başka bir düzenleyici seçin.");
		return;
	}
	writeCodeSettings();
	// Proje klasörü (zaten açık bir penceresi varsa o) ve dosya; code.cmd bir toplu iş dosyası: cmd ile.
	std::string arguments = ChildProcess::quoteArgument(toUtf8(m_paths.projectRoot));
	if (!file.empty()) {
		if (line > 0)
			arguments += " --goto " + ChildProcess::quoteArgument(std::format("{}:{}:{}", toUtf8(file), line, std::max(column, 1)));
		else
			arguments += " " + ChildProcess::quoteArgument(toUtf8(file));
	}
	wchar_t system[MAX_PATH];
	const UINT length = GetSystemDirectoryW(system, MAX_PATH);
	const fs::path cmd = fs::path(std::wstring(system, length)) / "cmd.exe";
	std::string error;
	if (!ChildProcess::launchDetached(cmd, "/d /s /c \"" + ChildProcess::quoteArgument(toUtf8(*code)) + " " + arguments + "\"", m_paths.projectRoot, &error))
		CATALYST_ERROR("Visual Studio Code başlatılamadı: {0}", error);
}

void ExternalEditor::writeCodeSettings() const {
	// VS Code'un C/C++ eklentisi için IntelliSense ayarları: motorun kullanıcı başlıkları ve script'ler.
	const fs::path directory = m_paths.projectRoot / ".vscode";
	const fs::path file = directory / "c_cpp_properties.json";
	const std::string defines = m_paths.configuration == "Debug" ? R"("CATALYST_DEBUG", "_DEBUG")"
		: m_paths.configuration == "Release" ? R"("CATALYST_RELEASE", "NDEBUG")" : R"("CATALYST_DIST", "NDEBUG")";
	const std::string content = std::format(
		"{{\n"
		"    \"configurations\": [\n"
		"        {{\n"
		"            \"name\": \"Catalyst\",\n"
		"            \"includePath\": [\n"
		"                \"{}\",\n"
		"                \"{}/**\"\n"
		"            ],\n"
		"            \"defines\": [{}, \"UNICODE\", \"_UNICODE\"],\n"
		"            \"cppStandard\": \"c++20\",\n"
		"            \"intelliSenseMode\": \"windows-msvc-x64\"\n"
		"        }}\n"
		"    ],\n"
		"    \"version\": 4\n"
		"}}\n",
		reinterpret_cast<const char*>((m_paths.engineRoot / "engine" / "include").lexically_normal().generic_u8string().c_str()),
		reinterpret_cast<const char*>(m_paths.scriptsDirectory.lexically_normal().generic_u8string().c_str()), defines);
	std::ifstream existing(file, std::ios::binary);
	const std::string current((std::istreambuf_iterator<char>(existing)), std::istreambuf_iterator<char>());
	existing.close();
	if (current == content)
		return;
	std::error_code ec;
	fs::create_directories(directory, ec);
	std::ofstream(file, std::ios::binary | std::ios::trunc) << content;
}
