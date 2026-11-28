#pragma once
#include "Core/Base.h"

#include <cstdint>

namespace Catalyst {
	// Sürecin bellek kullanımı (sızıntı testleri, ileride editörün profiler paneli). Desteklenmeyen platformda 0.
	struct ProcessMemoryUsage {
		uint64_t privateBytes = 0;	// sürecin kendine ayırdığı bellek (sürücülerin süreç içi ayırmaları dahil)
		uint64_t workingSet = 0;	// fiziksel bellekte duran kısım
	};

	CATALYST_API ProcessMemoryUsage getProcessMemoryUsage();
}
