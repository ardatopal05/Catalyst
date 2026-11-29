#pragma once

// Motorun her yerinde kullanılan temel makrolar.

// Public API işaretçisi (CATALYST_API): kullanıcı başlıklarıyla ortak, bkz. Catalyst/Export.h.
#include "Catalyst/Export.h"

#if defined(_MSC_VER)
	#define CATALYST_DEBUGBREAK() __debugbreak()
#else
	#include <csignal>
	#define CATALYST_DEBUGBREAK() std::raise(SIGTRAP)
#endif

#define CATALYST_BIT(x) (1u << (x))
