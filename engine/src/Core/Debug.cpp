#include "Catalyst/Debug.h"
#include "Log.h"
#include "Math/MathInterop.h"
#include "Renderer/DebugDraw.h"

using namespace Catalyst;

void Detail::writeLog(LogType type, std::string_view message) {
	switch (type) {
	case LogType::Info:
		CATALYST_INFO("{0}", message);
		break;
	case LogType::Warning:
		CATALYST_WARN("{0}", message);
		break;
	case LogType::Error:
		CATALYST_ERROR("{0}", message);
		break;
	}
}

void Debug::drawLine(const Vector3& from, const Vector3& to, const Color& color) {
	DebugDraw::line(toGlm(from), toGlm(to), toGlm(color));
}

void Debug::drawRay(const Vector3& origin, const Vector3& direction, const Color& color) {
	DebugDraw::ray(toGlm(origin), toGlm(direction), toGlm(color));
}

void Debug::drawArrow(const Vector3& from, const Vector3& to, const Color& color) {
	DebugDraw::arrow(toGlm(from), toGlm(to), toGlm(color));
}

void Debug::drawBox(const Vector3& center, const Vector3& size, const Color& color) {
	DebugDraw::box(toGlm(center), toGlm(size) * 0.5f, toGlm(color));
}

void Debug::drawSphere(const Vector3& center, float radius, const Color& color) {
	DebugDraw::sphere(toGlm(center), radius, toGlm(color));
}

void Debug::drawCircle(const Vector3& center, const Vector3& normal, float radius, const Color& color) {
	DebugDraw::circle(toGlm(center), toGlm(normal), radius, toGlm(color));
}
