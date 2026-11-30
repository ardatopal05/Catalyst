#include "Platform/SharedLibrary.h"

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#endif

#include <vector>

using namespace Catalyst;

namespace {
#ifdef _WIN32
	std::string systemErrorMessage(DWORD code) {
		wchar_t* buffer = nullptr;
		const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
		std::wstring text = length && buffer ? std::wstring(buffer, length) : std::wstring();
		if (buffer)
			LocalFree(buffer);
		while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' ' || text.back() == L'.'))
			text.pop_back();
		std::string result;
		if (!text.empty()) {
			const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
			result.resize(static_cast<size_t>(size));
			WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
		}
		return result.empty() ? std::to_string(code) : result + " (" + std::to_string(code) + ")";
	}
#endif
}

void* Platform::loadLibrary(const std::filesystem::path& path, std::string* error) {
#ifdef _WIN32
	// Bağımlılıklar (Catalyst.dll zaten yüklü) önce DLL'in kendi klasöründe, sonra sistemin olağan yollarında aranır.
	HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	if (!module && error)
		*error = systemErrorMessage(GetLastError());
	return module;
#else
	(void)path;
	if (error)
		*error = "bu platformda desteklenmiyor";
	return nullptr;
#endif
}

void Platform::freeLibrary(void* library) {
#ifdef _WIN32
	if (library)
		FreeLibrary(static_cast<HMODULE>(library));
#else
	(void)library;
#endif
}

void* Platform::getLibrarySymbol(void* library, const char* name) {
#ifdef _WIN32
	return library ? reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name)) : nullptr;
#else
	(void)library;
	(void)name;
	return nullptr;
#endif
}

void* Platform::getModuleOfAddress(const void* address) {
#ifdef _WIN32
	HMODULE module = nullptr;
	if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		static_cast<LPCWSTR>(address), &module))
		return nullptr;
	return module;
#else
	(void)address;
	return nullptr;
#endif
}

std::filesystem::path Platform::getModulePath(void* module) {
#ifdef _WIN32
	std::vector<wchar_t> buffer(MAX_PATH);
	for (;;) {
		const DWORD length = GetModuleFileNameW(static_cast<HMODULE>(module), buffer.data(), static_cast<DWORD>(buffer.size()));
		if (length == 0)
			return {};
		if (length < buffer.size())
			return std::filesystem::path(std::wstring(buffer.data(), length));
		buffer.resize(buffer.size() * 2);
	}
#else
	(void)module;
	return {};
#endif
}
