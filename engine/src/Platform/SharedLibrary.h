#pragma once
#include "Core/Base.h"

#include <filesystem>
#include <string>

namespace Catalyst::Platform {
	// Çalışma zamanında yüklenen paylaşımlı kütüphaneler (DLL; roadmap 8.3: oyunun GameModule'ü). Handle'lar opak.

	// Yükleyemezse nullptr ve error (sistemin mesajı).
	CATALYST_API void* loadLibrary(const std::filesystem::path& path, std::string* error = nullptr);
	CATALYST_API void freeLibrary(void* library);
	// Dışa açılmış bir sembolün adresi (extern "C" fonksiyon); yoksa nullptr.
	CATALYST_API void* getLibrarySymbol(void* library, const char* name);
	// Bir kod ya da veri adresinin ait olduğu modül (exe ya da DLL); bulunamazsa nullptr.
	CATALYST_API void* getModuleOfAddress(const void* address);
	// Modülün dosyası (nullptr: sürecin exe'si).
	CATALYST_API std::filesystem::path getModulePath(void* module);
}
