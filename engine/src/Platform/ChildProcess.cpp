#include "Platform/ChildProcess.h"

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#endif

#include <algorithm>
#include <cwctype>
#include <map>

using namespace Catalyst;

namespace {
#ifdef _WIN32
	std::wstring widen(const std::string& text) {
		if (text.empty())
			return {};
		const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
		std::wstring result(static_cast<size_t>(size), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
		return result;
	}

	std::string narrow(const wchar_t* text, int length) {
		if (length <= 0)
			return {};
		const int size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
		std::string result(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text, length, result.data(), size, nullptr, nullptr);
		return result;
	}

	std::string lastError(const char* what) {
		return std::string(what) + " başarısız (" + std::to_string(GetLastError()) + ")";
	}

	// Mevcut ortam + değişiklikler, CreateProcess'in beklediği biçimde (ad=değer\0...\0\0, ada göre sıralı).
	std::wstring makeEnvironment(const std::vector<std::pair<std::string, std::string>>& overrides) {
		struct CaseInsensitive {
			bool operator()(const std::wstring& a, const std::wstring& b) const {
				return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
					[](wchar_t x, wchar_t y) { return std::towupper(x) < std::towupper(y); });
			}
		};
		std::map<std::wstring, std::wstring, CaseInsensitive> variables;
		if (wchar_t* block = GetEnvironmentStringsW()) {
			for (const wchar_t* entry = block; *entry; entry += wcslen(entry) + 1) {
				const std::wstring text(entry);
				const size_t equals = text.find(L'=', 1);	// "=C:=C:\..." gibi gizli girdiler '=' ile başlar
				if (equals != std::wstring::npos)
					variables[text.substr(0, equals)] = text.substr(equals + 1);
			}
			FreeEnvironmentStringsW(block);
		}
		for (const auto& [name, value] : overrides)
			variables[widen(name)] = widen(value);
		std::wstring result;
		for (const auto& [name, value] : variables) {
			result += name;
			result += L'=';
			result += value;
			result += L'\0';
		}
		result += L'\0';
		return result;
	}

	bool isValidUtf8(const std::string& text) {
		return text.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0) > 0;
	}
#endif
}

std::string ChildProcess::quoteArgument(const std::string& argument) {
	if (!argument.empty() && argument.find_first_of(" \t\n\v\"") == std::string::npos)
		return argument;
	std::string result = "\"";
	for (size_t i = 0;; ++i) {
		size_t backslashes = 0;
		while (i < argument.size() && argument[i] == '\\') {
			++i;
			++backslashes;
		}
		if (i == argument.size()) {
			result.append(backslashes * 2, '\\');	// kapanan tırnaktan önce ters bölüler ikilenir
			break;
		}
		if (argument[i] == '"') {
			result.append(backslashes * 2 + 1, '\\');
			result += '"';
		}
		else {
			result.append(backslashes, '\\');
			result += argument[i];
		}
	}
	result += '"';
	return result;
}

ChildProcess::~ChildProcess() {
	if (isRunning())
		kill();
	close();
}

bool ChildProcess::start(const Options& options, std::string* error) {
#ifdef _WIN32
	if (m_process) {
		if (error)
			*error = "süreç zaten başlatılmış";
		return false;
	}
	SECURITY_ATTRIBUTES inherit{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
	HANDLE readPipe = nullptr, writePipe = nullptr;
	if (!CreatePipe(&readPipe, &writePipe, &inherit, 0)) {
		if (error)
			*error = lastError("CreatePipe");
		return false;
	}
	SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
	HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

	HANDLE job = CreateJobObjectW(nullptr, nullptr);
	if (job) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
	}

	std::string commandLine = quoteArgument(std::string(reinterpret_cast<const char*>(options.executable.u8string().c_str())));
	for (const std::string& argument : options.arguments)
		commandLine += " " + quoteArgument(argument);
	std::wstring wideCommandLine = widen(commandLine);
	std::wstring environment = options.environment.empty() ? std::wstring() : makeEnvironment(options.environment);

	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = input;
	startup.hStdOutput = writePipe;
	startup.hStdError = writePipe;
	PROCESS_INFORMATION process{};
	const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT;
	const BOOL created = CreateProcessW(options.executable.c_str(), wideCommandLine.data(), nullptr, nullptr, TRUE, flags,
		environment.empty() ? nullptr : environment.data(),
		options.workingDirectory.empty() ? nullptr : options.workingDirectory.c_str(), &startup, &process);
	const std::string createError = created ? std::string() : lastError("CreateProcess");
	CloseHandle(writePipe);	// yalnızca alt süreçte açık kalsın: o kapanınca okuma biter
	if (input != INVALID_HANDLE_VALUE)
		CloseHandle(input);
	if (!created) {
		CloseHandle(readPipe);
		if (job)
			CloseHandle(job);
		if (error)
			*error = createError;
		return false;
	}
	if (job)
		AssignProcessToJobObject(job, process.hProcess);
	ResumeThread(process.hThread);
	CloseHandle(process.hThread);

	m_process = process.hProcess;
	m_job = job;
	m_readPipe = readPipe;
	m_reader = std::thread([this] {
		char buffer[4096];
		DWORD read = 0;
		while (ReadFile(static_cast<HANDLE>(m_readPipe), buffer, sizeof(buffer), &read, nullptr) && read > 0) {
			std::lock_guard lock(m_mutex);
			m_raw.append(buffer, read);
		}
	});
	return true;
#else
	(void)options;
	if (error)
		*error = "bu platformda desteklenmiyor";
	return false;
#endif
}

bool ChildProcess::isRunning() {
#ifdef _WIN32
	return m_process && WaitForSingleObject(static_cast<HANDLE>(m_process), 0) == WAIT_TIMEOUT;
#else
	return false;
#endif
}

bool ChildProcess::wait(std::chrono::milliseconds timeout) {
#ifdef _WIN32
	if (!m_process)
		return true;
	if (WaitForSingleObject(static_cast<HANDLE>(m_process), static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
		return false;
	// Süreç bitti; boru, onu miras alan torunlar (ör. MSBuild düğümleri) kapanınca biter. Job onları da kapatır.
	if (m_job)
		TerminateJobObject(static_cast<HANDLE>(m_job), 0);
	if (m_reader.joinable())
		m_reader.join();
	return true;
#else
	(void)timeout;
	return true;
#endif
}

void ChildProcess::kill() {
#ifdef _WIN32
	if (m_job)
		TerminateJobObject(static_cast<HANDLE>(m_job), 1);
	else if (m_process)
		TerminateProcess(static_cast<HANDLE>(m_process), 1);
	if (m_process)
		WaitForSingleObject(static_cast<HANDLE>(m_process), 5000);
	if (m_reader.joinable())
		m_reader.join();
#endif
}

int ChildProcess::getExitCode() {
#ifdef _WIN32
	DWORD code = 0;
	if (!m_process || isRunning() || !GetExitCodeProcess(static_cast<HANDLE>(m_process), &code))
		return -1;
	return static_cast<int>(code);
#else
	return -1;
#endif
}

std::string ChildProcess::getOutput() {
	std::string raw;
	{
		std::lock_guard lock(m_mutex);
		raw = m_raw;
	}
#ifdef _WIN32
	if (isValidUtf8(raw))
		return raw;
	// Konsol araçları (cl.exe, MSBuild) boruya konsolun OEM kod sayfasıyla yazar.
	const UINT codePage = GetOEMCP();
	const int size = MultiByteToWideChar(codePage, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
	std::wstring wide(static_cast<size_t>(size), L'\0');
	MultiByteToWideChar(codePage, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), size);
	return narrow(wide.data(), size);
#else
	return raw;
#endif
}

std::optional<ChildProcess::Result> ChildProcess::run(const Options& options, std::chrono::milliseconds timeout, std::string* error) {
	ChildProcess process;
	if (!process.start(options, error))
		return std::nullopt;
	if (!process.wait(timeout)) {
		process.kill();
		if (error)
			*error = "zaman aşımı";
		return std::nullopt;
	}
	return Result{ process.getExitCode(), process.getOutput() };
}

bool ChildProcess::launchDetached(const std::filesystem::path& executable, const std::string& commandLine,
	const std::filesystem::path& workingDirectory, std::string* error, uint32_t* processId) {
#ifdef _WIN32
	std::string full = quoteArgument(std::string(reinterpret_cast<const char*>(executable.u8string().c_str())));
	if (!commandLine.empty())
		full += " " + commandLine;
	std::wstring wide = widen(full);
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	// CREATE_NO_WINDOW yalnızca konsol programlarını etkiler (ör. code.cmd'yi çalıştıran cmd): pencere açılmaz.
	// Editör bir iş nesnesinin (Job) içinde çalışıyorsa (ör. bir başlatıcı) açılan IDE onunla kapanmasın: Job'dan ayrılır;
	// Job buna izin vermiyorsa ayrılmadan.
	const DWORD flags = CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP;
	const wchar_t* directory = workingDirectory.empty() ? nullptr : workingDirectory.c_str();
	BOOL created = CreateProcessW(executable.c_str(), wide.data(), nullptr, nullptr, FALSE, flags | CREATE_BREAKAWAY_FROM_JOB, nullptr, directory,
		&startup, &process);
	if (!created && GetLastError() == ERROR_ACCESS_DENIED)
		created = CreateProcessW(executable.c_str(), wide.data(), nullptr, nullptr, FALSE, flags, nullptr, directory, &startup, &process);
	if (!created) {
		if (error)
			*error = lastError("CreateProcess");
		return false;
	}
	if (processId)
		*processId = static_cast<uint32_t>(process.dwProcessId);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return true;
#else
	(void)executable;
	(void)commandLine;
	(void)workingDirectory;
	(void)processId;
	if (error)
		*error = "bu platformda desteklenmiyor";
	return false;
#endif
}

void ChildProcess::close() {
#ifdef _WIN32
	if (m_reader.joinable())
		m_reader.join();
	for (void** handle : { &m_process, &m_job, &m_readPipe }) {
		if (*handle)
			CloseHandle(static_cast<HANDLE>(*handle));
		*handle = nullptr;
	}
#endif
}
