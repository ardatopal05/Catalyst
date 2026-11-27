#pragma once
#include "Core/Log/Log.h"

// Motor içi log makroları -> "CATALYST" logger'ı. Dist derlemede kapanır.
#define CATALYST_CORE_TRACE(...)	CATALYST_LOG_CALL(::Catalyst::Log::getCoreLogger(), trace, __VA_ARGS__)
#define CATALYST_CORE_INFO(...)		CATALYST_LOG_CALL(::Catalyst::Log::getCoreLogger(), info, __VA_ARGS__)
#define CATALYST_CORE_WARN(...)		CATALYST_LOG_CALL(::Catalyst::Log::getCoreLogger(), warn, __VA_ARGS__)
#define CATALYST_CORE_ERROR(...)	CATALYST_LOG_CALL(::Catalyst::Log::getCoreLogger(), error, __VA_ARGS__)
#define CATALYST_CORE_CRITICAL(...)	CATALYST_LOG_CALL(::Catalyst::Log::getCoreLogger(), critical, __VA_ARGS__)
