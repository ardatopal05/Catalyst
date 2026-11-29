#pragma once

#include <cmath>
#include <limits>

namespace Catalyst {
	// Unity'deki Mathf'in karşılığı: float için sık kullanılan sabitler ve yardımcılar. Açılar derecedir.
	namespace Mathf {
		inline constexpr float PI = 3.14159265358979323846f;
		inline constexpr float Deg2Rad = PI / 180.0f;		// derece * Deg2Rad = radyan
		inline constexpr float Rad2Deg = 180.0f / PI;		// radyan * Rad2Deg = derece
		inline constexpr float Epsilon = 1.0e-6f;
		inline constexpr float Infinity = std::numeric_limits<float>::infinity();

		constexpr float abs(float value) { return value < 0.0f ? -value : value; }
		// İsimler parantez içinde: <windows.h>'ın min/max makroları (NOMINMAX tanımsızsa) bu bildirimleri bozmasın.
		constexpr float(min)(float a, float b) { return a < b ? a : b; }
		constexpr float(max)(float a, float b) { return a > b ? a : b; }
		constexpr float sign(float value) { return value < 0.0f ? -1.0f : 1.0f; }
		constexpr float clamp(float value, float low, float high) { return value < low ? low : (value > high ? high : value); }
		constexpr float clamp01(float value) { return clamp(value, 0.0f, 1.0f); }

		// a'dan b'ye t oranında (t 0..1'e sıkıştırılır).
		constexpr float lerp(float a, float b, float t) { return a + (b - a) * clamp01(t); }
		constexpr float lerpUnclamped(float a, float b, float t) { return a + (b - a) * t; }
		// lerp'in tersi: value, a ile b arasında hangi oranda (0..1).
		constexpr float inverseLerp(float a, float b, float value) { return a != b ? clamp01((value - a) / (b - a)) : 0.0f; }
		// current'ı target'a en fazla maxDelta kadar yaklaştırır.
		constexpr float moveTowards(float current, float target, float maxDelta) {
			return abs(target - current) <= maxDelta ? target : current + sign(target - current) * maxDelta;
		}
		// 0..1 arasında yumuşak geçiş (başta ve sonda yavaşlar).
		constexpr float smoothStep(float from, float to, float t) {
			const float x = clamp01(t);
			return lerpUnclamped(from, to, x * x * (3.0f - 2.0f * x));
		}
		// İki değer neredeyse eşit mi (float karşılaştırması için).
		inline bool approximately(float a, float b) { return std::abs(b - a) < (max)(1.0e-6f * (max)(std::abs(a), std::abs(b)), Epsilon * 8.0f); }

		inline float sqrt(float value) { return std::sqrt(value); }
		inline float pow(float value, float power) { return std::pow(value, power); }
		inline float exp(float power) { return std::exp(power); }
		inline float log(float value) { return std::log(value); }
		inline float floor(float value) { return std::floor(value); }
		inline float ceil(float value) { return std::ceil(value); }
		inline float round(float value) { return std::round(value); }

		// Trigonometri, Unity'deki ve matematikteki gibi radyan alır/döner (ör. dalga: Mathf::sin(zaman * hız)).
		// Dönüş ve açı alan motor API'leri (Transform::rotate, Quaternion::euler, Vector3::angle) ise derecedir.
		inline float sin(float radians) { return std::sin(radians); }
		inline float cos(float radians) { return std::cos(radians); }
		inline float tan(float radians) { return std::tan(radians); }
		inline float asin(float value) { return std::asin(clamp(value, -1.0f, 1.0f)); }
		inline float acos(float value) { return std::acos(clamp(value, -1.0f, 1.0f)); }
		inline float atan(float value) { return std::atan(value); }
		inline float atan2(float y, float x) { return std::atan2(y, x); }

		// t'yi 0..length aralığında başa sarar (ör. açıları 0..360'ta tutmak).
		inline float repeat(float t, float length) { return length > 0.0f ? clamp(t - std::floor(t / length) * length, 0.0f, length) : 0.0f; }
		// t'yi 0..length..0 diye gidip gelen bir değere çevirir.
		inline float pingPong(float t, float length) {
			const float x = repeat(t, length * 2.0f);
			return length - abs(x - length);
		}
		// İki açı arasındaki en kısa fark (derece, -180..180).
		inline float deltaAngle(float current, float target) {
			float delta = repeat(target - current, 360.0f);
			if (delta > 180.0f)
				delta -= 360.0f;
			return delta;
		}
	}
}
