#pragma once
#include "Core/Log/Log.h"

// İstemci (sandbox / oyun) log makroları -> "SANDBOX" logger'ı. Dist derlemede kapanır.
// Motor içi kod bunları değil, Core/Log/EngineLog.h'deki CATALYST_CORE_* makrolarını kullanır.
#define CATALYST_TRACE(...)		CATALYST_LOG_CALL(::Catalyst::Log::getClientLogger(), trace, __VA_ARGS__)
#define CATALYST_INFO(...)		CATALYST_LOG_CALL(::Catalyst::Log::getClientLogger(), info, __VA_ARGS__)
#define CATALYST_WARN(...)		CATALYST_LOG_CALL(::Catalyst::Log::getClientLogger(), warn, __VA_ARGS__)
#define CATALYST_ERROR(...)		CATALYST_LOG_CALL(::Catalyst::Log::getClientLogger(), error, __VA_ARGS__)
#define CATALYST_CRITICAL(...)	CATALYST_LOG_CALL(::Catalyst::Log::getClientLogger(), critical, __VA_ARGS__)
