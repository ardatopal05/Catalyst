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