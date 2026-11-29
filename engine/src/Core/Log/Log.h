#pragma once
#include "Core/Base.h"
#include "Core/Log/LogBuffer.h"

#include <spdlog/spdlog.h>
#include <filesystem>
#include <memory>

namespace Catalyst {
	class CATALYST_API Log {
	public:
		// Konsol + dosya sink'leri ile "CATALYST" (motor) ve "SANDBOX" (istemci) logger'larını kurar.
		// Birden fazla çağrılması zararsızdır (ilki geçerli).
		static void init(const std::filesystem::path& logFile = "Catalyst.log");
		static void shutdown();
		static bool isInitialized() { return s_coreLogger != nullptr; }

		// Her iki logger'a yeni bir hedef ekler.
		static void addSink(const spdlog::sink_ptr& sink);

		// Son mesajların bellekteki kopyası (debug UI'daki log konsolu bunu okur).
		static LogBuffer& getBuffer() { return s_buffer; }

		static std::shared_ptr<spdlog::logger>& getCoreLogger() { return s_coreLogger; }
		static std::shared_ptr<spdlog::logger>& getClientLogger() { return s_clientLogger; }
	private:
		static std::shared_ptr<spdlog::logger> s_coreLogger;
		static std::shared_ptr<spdlog::logger> s_clientLogger;
		static LogBuffer s_buffer;
	};
}

// Log makrolarının ortak çekirdeği (CATALYST_CORE_* ve CATALYST_* bunu kullanır).
// Log::init()'ten önce (ya da shutdown'dan sonra) yapılan çağrılar sessizce yok sayılır; çökme olmaz.
#ifndef CATALYST_DIST
	#define CATALYST_LOG_CALL(logger, level, ...) \
		do { if (auto* catalystLogger_ = (logger).get()) catalystLogger_->level(__VA_ARGS__); } while (false)
#else
	// Dist'te log kapalı: çağrı derlenir (format/tip kontrolü yapılır, "kullanılmayan değişken" uyarısı çıkmaz)
	// ama hiçbir zaman çalışmaz ve argümanları değerlendirilmez.
	#define CATALYST_LOG_CALL(logger, level, ...) \
		do { if constexpr (false) { (logger)->level(__VA_ARGS__); } } while (false)
#endif
