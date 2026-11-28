#include "Platform/ProcessMemory.h"

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <psapi.h>
#endif

using namespace Catalyst;

ProcessMemoryUsage Catalyst::getProcessMemoryUsage() {
	ProcessMemoryUsage usage;
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS_EX counters{};
	counters.cb = sizeof(counters);
	// K32 sürümü kernel32'de: psapi.lib gerekmez.
	if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {
		usage.privateBytes = counters.PrivateUsage;
		usage.workingSet = counters.WorkingSetSize;
	}
#endif
	return usage;
}
