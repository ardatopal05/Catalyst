#pragma once
#include <spdlog/spdlog.h>
#include <memory>

namespace Catalyst {
	class Log {
	public:
		static void init();
		static std::shared_ptr<spdlog::logger>& getCoreLogger() { return s_coreLogger; }
		static std::shared_ptr<spdlog::logger>& getClientLogger() { return s_clientLogger; }
	private:
		static std::shared_ptr<spdlog::logger> s_coreLogger, s_clientLogger;
	};
}

// Log makrolarının ortak çekirdeği (CATALYST_CORE_* ve CATALYST_* bunu kullanır).
#ifndef CATALYST_DIST
	#define CATALYST_LOG_CALL(logger, level, ...) (logger)->level(__VA_ARGS__)
#else
	// Dist'te log kapalı: çağrı derlenir (format/tip kontrolü yapılır, "kullanılmayan değişken" uyarısı çıkmaz)
	// ama hiçbir zaman çalışmaz ve argümanları değerlendirilmez.
	#define CATALYST_LOG_CALL(logger, level, ...) do { if constexpr (false) { (logger)->level(__VA_ARGS__); } } while (false)
#endif
