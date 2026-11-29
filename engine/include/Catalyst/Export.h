#pragma once

// Public API işaretçisi (roadmap 8.1). Motor bir DLL'dir (Catalyst.dll): motorun kendisi derlenirken
// (CATALYST_BUILD_DLL) işaretli tipler ve fonksiyonlar dışa açılır, motoru kullananlarda (editör, sandbox, testler,
// oyunun GameModule'ü) içeri alınır. Kullanıcı başlıkları (engine/include/Catalyst/) yalnızca bunu ve standart
// kütüphaneyi include eder.
#if defined(CATALYST_BUILD_DLL)
	#define CATALYST_API __declspec(dllexport)
#else
	#define CATALYST_API __declspec(dllimport)
#endif
