#include "Core/Log/Log.h"
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/details/null_mutex.h>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
#endif

#include <chrono>
#include <ctime>
#include <format>
#include <vector>

using namespace Catalyst;

std::shared_ptr<spdlog::logger> Log::s_coreLogger, Log::s_clientLogger;
LogBuffer Log::s_buffer;

namespace {
	// Mesajları LogBuffer'a kopyalayan hedef. Kilitlemeyi LogBuffer yapar.
	class LogBufferSink final : public spdlog::sinks::base_sink<spdlog::details::null_mutex> {
	public:
		explicit LogBufferSink(LogBuffer& buffer) : m_buffer(buffer) {}
	protected:
		void sink_it_(const spdlog::details::log_msg& message) override {
			LogEntry entry;
			switch (message.level) {
			case spdlog::level::trace:    entry.level = LogLevel::Trace; break;
			case spdlog::level::debug:    entry.level = LogLevel::Debug; break;
			case spdlog::level::info:     entry.level = LogLevel::Info; break;
			case spdlog::level::warn:     entry.level = LogLevel::Warn; break;
			case spdlog::level::err:      entry.level = LogLevel::Error; break;
			default:                      entry.level = LogLevel::Critical; break;
			}
			// Yerel saat C API'siyle: std::chrono::current_zone() MSVC'de saat dilimi veritabanını hiç serbest bırakmaz
			// ve Debug CRT'nin sızıntı raporunu ~1000 blokla doldurur (gerçek sızıntıları gizler).
			const std::time_t seconds = std::chrono::system_clock::to_time_t(message.time);
			std::tm local{};
			localtime_s(&local, &seconds);
			const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(message.time.time_since_epoch()).count() % 1000;
			entry.time = std::format("{:02}:{:02}:{:02}.{:03}", local.tm_hour, local.tm_min, local.tm_sec, milliseconds);
			entry.logger.assign(message.logger_name.data(), message.logger_name.size());
			entry.message.assign(message.payload.data(), message.payload.size());
			m_buffer.add(std::move(entry));
		}
		void flush_() override {}
	private:
		LogBuffer& m_buffer;
	};
}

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
	sinks.push_back(std::make_shared<LogBufferSink>(s_buffer));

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
