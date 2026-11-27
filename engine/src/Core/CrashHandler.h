#pragma once
#include "Core/Base.h"

#include <filesystem>

namespace Catalyst {
	// İşlenmemiş bir istisna (access violation, assert'in debug break'i debugger yokken, vb.) süreci öldürmeden önce:
	//   - istisna kodu, adresi ve modül+offset'i CRITICAL olarak log'a yazar ve log'u diske boşaltır,
	//   - verilen klasöre bir minidump (.dmp) bırakır: Visual Studio / WinDbg ile açılıp çökme anındaki
	//     call stack ve değişkenler incelenebilir (yanındaki .pdb'lerle).
	// Debugger bağlıyken devreye girmez (debugger istisnayı kendisi yakalar).
	class CATALYST_API CrashHandler {
	public:
		static void install(const std::filesystem::path& dumpDirectory = "Crashes");
		static void uninstall();
	};
}
