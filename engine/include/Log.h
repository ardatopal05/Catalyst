#pragma once
#include "../src/Core/Log/Log.h"

#define CATALYST_TRACE(...)		::Catalyst::Log::getCoreLogger()->trace(__VA_ARGS__)
#define CATALYST_INFO(...)			::Catalyst::Log::getCoreLogger()->info(__VA_ARGS__)
#define CATALYST_WARN(...)			::Catalyst::Log::getCoreLogger()->warn(__VA_ARGS__)
#define CATALYST_ERROR(...)		::Catalyst::Log::getCoreLogger()->error(__VA_ARGS__)
#define CATALYST_CRITICAL(...)		::Catalyst::Log::getCoreLogger()->critical(__VA_ARGS__)