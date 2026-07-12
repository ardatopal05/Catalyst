#pragma once
#include "Log.h"

#define CATALYST_CORE_TRACE(...)		::Catalyst::Log::getCoreLogger()->trace(__VA_ARGS__)
#define CATALYST_CORE_INFO(...)			::Catalyst::Log::getCoreLogger()->info(__VA_ARGS__)
#define CATALYST_CORE_WARN(...)			::Catalyst::Log::getCoreLogger()->warn(__VA_ARGS__)
#define CATALYST_CORE_ERROR(...)		::Catalyst::Log::getCoreLogger()->error(__VA_ARGS__)
#define CATALYST_CORE_CRITICAL(...)		::Catalyst::Log::getCoreLogger()->critical(__VA_ARGS__)