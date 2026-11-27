#include "Core/Log/Log.h"
#include <spdlog/sinks/stdout_color_sinks.h>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
#endif

using namespace Catalyst;

std::shared_ptr<spdlog::logger> Log::s_coreLogger, Log::s_clientLogger;

void Log::init() {
#ifdef _WIN32
	// Kaynaklar /utf-8 ile derlenir, log mesajları UTF-8'dir. Konsol varsayılan OEM kod sayfasında
	// (ör. 857) kalırsa Türkçe karakterler bozuk görünür.
	SetConsoleOutputCP(CP_UTF8);
#endif
	spdlog::set_pattern("%^%n: %v%$");

	s_coreLogger = spdlog::stdout_color_mt("CATALYST");
	s_coreLogger->set_level(spdlog::level::trace);

	s_clientLogger = spdlog::stdout_color_mt("SANDBOX");
	s_clientLogger->set_level(spdlog::level::trace);
}
