#include "Platform/ComApartment.h"
#include "Core/Log/EngineLog.h"

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <objbase.h>
#endif

using namespace Catalyst;

namespace {
	bool s_initialized = false;	// CoInitializeEx başarılı: kapanışta CoUninitialize
}

void ComApartment::initializeMainThread() {
#ifdef _WIN32
	if (s_initialized)
		return;
	const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	s_initialized = SUCCEEDED(result);
	if (result == RPC_E_CHANGED_MODE)
		CATALYST_CORE_WARN("COM bu thread'de çok iş parçacıklı (MTA) açılmış; dosya seçme pencereleri açılmayabilir.");
#endif
}

void ComApartment::shutdownMainThread() {
#ifdef _WIN32
	if (s_initialized)
		CoUninitialize();
	s_initialized = false;
#endif
}
