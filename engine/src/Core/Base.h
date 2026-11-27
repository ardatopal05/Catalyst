#pragma once

// Motorun her yerinde kullanılan temel makrolar.

// Public API işaretçisi. Şimdilik boş; Faz 8'de motor DLL'e geçince
// CATALYST_BUILD_DLL tanımlıyken __declspec(dllexport), değilken __declspec(dllimport) olacak.
// Public sınıflara (Application, Layer, Window, Input, Log, ...) şimdiden eklenir.
#define CATALYST_API

#if defined(_MSC_VER)
	#define CATALYST_DEBUGBREAK() __debugbreak()
#else
	#include <csignal>
	#define CATALYST_DEBUGBREAK() std::raise(SIGTRAP)
#endif

#define CATALYST_BIT(x) (1u << (x))
