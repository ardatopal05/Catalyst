#include "Core/CrashHandler.h"
#include "Core/Log/EngineLog.h"

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
	#include <dbghelp.h>
	#pragma comment(lib, "dbghelp.lib")
#endif

#include <chrono>
#include <format>
#include <string>

using namespace Catalyst;

#ifdef _WIN32
namespace {
	std::filesystem::path s_dumpDirectory;
	LPTOP_LEVEL_EXCEPTION_FILTER s_previousFilter = nullptr;
	bool s_installed = false;

	const char* describeException(DWORD code) {
		switch (code) {
		case EXCEPTION_ACCESS_VIOLATION:      return "access violation";
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
		case EXCEPTION_BREAKPOINT:            return "breakpoint (assert?)";
		case EXCEPTION_DATATYPE_MISALIGNMENT: return "datatype misalignment";
		case EXCEPTION_ILLEGAL_INSTRUCTION:   return "illegal instruction";
		case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "integer divide by zero";
		case EXCEPTION_STACK_OVERFLOW:        return "stack overflow";
		case EXCEPTION_IN_PAGE_ERROR:         return "in-page error";
		case 0xE06D7363:                      return "C++ exception";
		default:                              return "unknown";
		}
	}

	// Adresin hangi modülde (exe/dll) olduğunu ve modül başına göre offset'ini bulur.
	std::string describeAddress(const void* address) {
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				static_cast<LPCWSTR>(address), &module) || !module)
			return std::format("{}", address);
		char modulePath[MAX_PATH] = {};
		GetModuleFileNameA(module, modulePath, MAX_PATH);
		const uintptr_t offset = reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module);
		return std::format("{}+0x{:X}", std::filesystem::path(modulePath).filename().string(), offset);
	}

	std::filesystem::path writeMinidump(EXCEPTION_POINTERS* exception) {
		std::error_code ec;
		std::filesystem::create_directories(s_dumpDirectory, ec);
		// Dosya adında yerel saat (log dosyasındaki zaman damgalarıyla karşılaştırılabilsin).
		const std::chrono::zoned_time localNow{ std::chrono::current_zone(), std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()) };
		const std::filesystem::path path = std::filesystem::absolute(s_dumpDirectory, ec) /
			std::format("Catalyst-{:%Y%m%d-%H%M%S}-{}.dmp", localNow, GetCurrentProcessId());

		const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return {};

		MINIDUMP_EXCEPTION_INFORMATION info{};
		info.ThreadId = GetCurrentThreadId();
		info.ExceptionPointers = exception;
		info.ClientPointers = FALSE;
		const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
		const BOOL written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, &info, nullptr, nullptr);
		CloseHandle(file);
		return written ? path : std::filesystem::path();
	}

	LONG WINAPI onUnhandledException(EXCEPTION_POINTERS* exception) {
		const DWORD code = exception->ExceptionRecord->ExceptionCode;
		const void* address = exception->ExceptionRecord->ExceptionAddress;
		CATALYST_CORE_CRITICAL("ÇÖKME: {0} (0x{1:08X}), adres {2}", describeException(code), static_cast<uint32_t>(code), describeAddress(address));
		if (code == EXCEPTION_ACCESS_VIOLATION && exception->ExceptionRecord->NumberParameters >= 2) {
			const ULONG_PTR operation = exception->ExceptionRecord->ExceptionInformation[0];
			const ULONG_PTR target = exception->ExceptionRecord->ExceptionInformation[1];
			CATALYST_CORE_CRITICAL("  {0} adresine {1} sırasında", reinterpret_cast<const void*>(target), operation == 0 ? "okuma" : operation == 1 ? "yazma" : "çalıştırma");
		}

		const std::filesystem::path dump = writeMinidump(exception);
		if (!dump.empty())
			CATALYST_CORE_CRITICAL("Minidump yazıldı: {0} (Visual Studio ile aç, .pdb'ler yanında olmalı)", dump.string());
		else
			CATALYST_CORE_CRITICAL("Minidump yazılamadı.");

		if (auto& logger = Log::getCoreLogger())
			logger->flush();
		if (auto& logger = Log::getClientLogger())
			logger->flush();

		return s_previousFilter ? s_previousFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
	}
}

void CrashHandler::install(const std::filesystem::path& dumpDirectory) {
	if (s_installed)
		return;
	s_dumpDirectory = dumpDirectory;
	s_previousFilter = SetUnhandledExceptionFilter(onUnhandledException);
	s_installed = true;
}

void CrashHandler::uninstall() {
	if (!s_installed)
		return;
	SetUnhandledExceptionFilter(s_previousFilter);
	s_previousFilter = nullptr;
	s_installed = false;
}
#else
void CrashHandler::install(const std::filesystem::path&) {}
void CrashHandler::uninstall() {}
#endif
