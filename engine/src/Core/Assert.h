#pragma once
#include "Core/Base.h"
#include "Core/Log/Log.h"

#include <utility>

// Assert'ler: programcı hatalarını yakalar. Başarısız olursa CRITICAL log + debugger'da durma.
//
//   CATALYST_CORE_ASSERT(cond)                 motor içi, mesajsız
//   CATALYST_CORE_ASSERT(cond, "fmt {}", x)    motor içi, mesajlı
//   CATALYST_ASSERT(...)                       istemci (sandbox / oyun) kodu
//   CATALYST_CORE_VERIFY / CATALYST_VERIFY     ASSERT gibi, ama Dist'te de ifade ÇALIŞIR (yalnızca kontrol kalkar)
//
// Debug ve Release'te açık, Dist'te kapalı.

#ifndef CATALYST_DIST
	#define CATALYST_ENABLE_ASSERTS
#endif

namespace Catalyst::Detail {
	inline void reportAssertFailure(const std::shared_ptr<spdlog::logger>& logger, const char* expression, const char* file, int line) {
		if (logger) logger->critical("Assertion failed: {} ({}:{})", expression, file, line);
	}

	template<typename... Args>
	void reportAssertFailure(const std::shared_ptr<spdlog::logger>& logger, const char* expression, const char* file, int line,
		spdlog::format_string_t<Args...> message, Args&&... args) {
		if (logger) logger->critical("Assertion failed: {} ({}:{}): {}", expression, file, line, fmt::format(message, std::forward<Args>(args)...));
	}
}

#ifdef CATALYST_ENABLE_ASSERTS
	#define CATALYST_INTERNAL_ASSERT(logger, cond, ...) \
		do { \
			if (!(cond)) { \
				::Catalyst::Detail::reportAssertFailure((logger), #cond, __FILE__, __LINE__ __VA_OPT__(,) __VA_ARGS__); \
				CATALYST_DEBUGBREAK(); \
			} \
		} while (false)

	#define CATALYST_CORE_ASSERT(cond, ...)	CATALYST_INTERNAL_ASSERT(::Catalyst::Log::getCoreLogger(), cond __VA_OPT__(,) __VA_ARGS__)
	#define CATALYST_ASSERT(cond, ...)		CATALYST_INTERNAL_ASSERT(::Catalyst::Log::getClientLogger(), cond __VA_OPT__(,) __VA_ARGS__)
	#define CATALYST_CORE_VERIFY(cond, ...)	CATALYST_CORE_ASSERT(cond __VA_OPT__(,) __VA_ARGS__)
	#define CATALYST_VERIFY(cond, ...)		CATALYST_ASSERT(cond __VA_OPT__(,) __VA_ARGS__)
#else
	// sizeof: ifade derlenir (değişkenler "kullanılmış" sayılır) ama çalıştırılmaz.
	#define CATALYST_CORE_ASSERT(cond, ...)	do { (void)sizeof(!(cond)); } while (false)
	#define CATALYST_ASSERT(cond, ...)		do { (void)sizeof(!(cond)); } while (false)
	#define CATALYST_CORE_VERIFY(cond, ...)	do { (void)(cond); } while (false)
	#define CATALYST_VERIFY(cond, ...)		do { (void)(cond); } while (false)
#endif
