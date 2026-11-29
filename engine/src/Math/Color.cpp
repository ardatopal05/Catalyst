#include "Catalyst/Math/Color.h"

#include <cmath>

using namespace Catalyst;

namespace {
	float srgbToLinear(float value) {
		return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
}

Color Color::fromHSV(float hueDegrees, float saturation, float value, float alpha) {
	const float h = Mathf::repeat(hueDegrees, 360.0f) / 60.0f;
	const float s = Mathf::clamp01(saturation), v = Mathf::clamp01(value);
	const float c = v * s;
	const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
	const float m = v - c;
	float r = 0.0f, g = 0.0f, b = 0.0f;
	if (h < 1.0f) { r = c; g = x; }
	else if (h < 2.0f) { r = x; g = c; }
	else if (h < 3.0f) { g = c; b = x; }
	else if (h < 4.0f) { g = x; b = c; }
	else if (h < 5.0f) { r = x; b = c; }
	else { r = c; b = x; }
	return { r + m, g + m, b + m, alpha };
}

Color Color::toLinear() const {
	return { srgbToLinear(r), srgbToLinear(g), srgbToLinear(b), a };
}
