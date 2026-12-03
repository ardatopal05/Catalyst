#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Vector3.h"

#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace Catalyst {
	namespace Detail {
		enum class LogType { Info, Warning, Error };
		CATALYST_API void writeLog(LogType type, std::string_view message);
	}

	// Konsola mesaj yazma ve sahneye geçici çizimler (hata ayıklamak için).
	//   Debug::log("Can: {}", health);   Debug::warning("..."); Debug::error("...");
	//   Debug::drawLine(start, end, Color::red);
	// {} yer tutucuları sırayla argümanlarla doldurulur; Vector3, Quaternion ve Color da yazılabilir ("{:.2f}" ondalık sayısı).
	// Dağıtım (Dist) derlemesinde mesajlar yazılmaz.
	namespace Debug {
		inline void log(std::string_view message) { Detail::writeLog(Detail::LogType::Info, message); }
		inline void warning(std::string_view message) { Detail::writeLog(Detail::LogType::Warning, message); }
		inline void error(std::string_view message) { Detail::writeLog(Detail::LogType::Error, message); }

		template<typename... Args>
		void log(std::format_string<Args...> format, Args&&... args) {
#ifndef CATALYST_DIST
			Detail::writeLog(Detail::LogType::Info, std::format(format, std::forward<Args>(args)...));
#else
			((void)format, ..., (void)args);
#endif
		}
		template<typename... Args>
		void warning(std::format_string<Args...> format, Args&&... args) {
#ifndef CATALYST_DIST
			Detail::writeLog(Detail::LogType::Warning, std::format(format, std::forward<Args>(args)...));
#else
			((void)format, ..., (void)args);
#endif
		}
		template<typename... Args>
		void error(std::format_string<Args...> format, Args&&... args) {
#ifndef CATALYST_DIST
			Detail::writeLog(Detail::LogType::Error, std::format(format, std::forward<Args>(args)...));
#else
			((void)format, ..., (void)args);
#endif
		}

		// Bu frame için sahneye çizim (yalnızca bir frame görünür; her frame yeniden çizin). Sahne görünümünde, Işıklandırma
		// panelinde "Debug çizimleri" açıkken görünür.
		CATALYST_API void drawLine(const Vector3& from, const Vector3& to, const Color& color = Color::white);
		CATALYST_API void drawRay(const Vector3& origin, const Vector3& direction, const Color& color = Color::white);
		CATALYST_API void drawArrow(const Vector3& from, const Vector3& to, const Color& color = Color::white);
		// size: kutunun tam boyutu (ör. Vector3::one birim küp).
		CATALYST_API void drawBox(const Vector3& center, const Vector3& size, const Color& color = Color::white);
		CATALYST_API void drawSphere(const Vector3& center, float radius, const Color& color = Color::white);
		CATALYST_API void drawCircle(const Vector3& center, const Vector3& normal, float radius, const Color& color = Color::white);
	}
}
