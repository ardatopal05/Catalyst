#include "Core/Log/Log.h"
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
#endif

#include <vector>

using namespace Catalyst;

std::shared_ptr<spdlog::logger> Log::s_coreLogger, Log::s_clientLogger;

void Log::init(const std::filesystem::path& logFile) {
	if (isInitialized())
		return;

#ifdef _WIN32
	// Kaynaklar /utf-8 ile derlenir, log mesajları UTF-8'dir. Konsol varsayılan OEM kod sayfasında
	// (ör. 857) kalırsa Türkçe karakterler bozuk görünür.
	SetConsoleOutputCP(CP_UTF8);
#endif

	std::vector<spdlog::sink_ptr> sinks;

	auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
	consoleSink->set_pattern("%^[%T] %n: %v%$");
	sinks.push_back(consoleSink);

	try {
		auto fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logFile.string(), /*truncate*/ true);
		fileSink->set_pattern("[%Y-%m-%d %T.%e] [%l] %n: %v");
		sinks.push_back(fileSink);
	}
	catch (const spdlog::spdlog_ex& e) {
		// Dosya açılamazsa (ör. salt okunur klasör) yalnızca konsola yazmaya devam edilir.
		consoleSink->log(spdlog::details::log_msg("CATALYST", spdlog::level::warn,
			std::string("Log dosyası açılamadı: ") + e.what()));
	}

	// Debug'da her mesaj hemen diske yazılır: süreç çökerse son satırlar kaybolmasın (teşhis için).
	// Diğer konfigürasyonlarda yalnızca uyarı ve üstü (performans).
#ifdef CATALYST_DEBUG
	constexpr spdlog::level::level_enum flushLevel = spdlog::level::trace;
#else
	constexpr spdlog::level::level_enum flushLevel = spdlog::level::warn;
#endif

	s_coreLogger = std::make_shared<spdlog::logger>("CATALYST", sinks.begin(), sinks.end());
	s_coreLogger->set_level(spdlog::level::trace);
	s_coreLogger->flush_on(flushLevel);

	s_clientLogger = std::make_shared<spdlog::logger>("SANDBOX", sinks.begin(), sinks.end());
	s_clientLogger->set_level(spdlog::level::trace);
	s_clientLogger->flush_on(flushLevel);
}

void Log::shutdown() {
	if (s_coreLogger) s_coreLogger->flush();
	if (s_clientLogger) s_clientLogger->flush();
	s_clientLogger.reset();
	s_coreLogger.reset();
}

void Log::addSink(const spdlog::sink_ptr& sink) {
	if (s_coreLogger) s_coreLogger->sinks().push_back(sink);
	if (s_clientLogger) s_clientLogger->sinks().push_back(sink);
}
