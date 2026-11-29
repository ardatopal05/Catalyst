#pragma once
#include "Catalyst/Math/Formatting.h"
#include "Catalyst/Math/Mathf.h"

namespace Catalyst {
	// 2 bileşenli vektör (ekran konumu, fare hareketi, UV). Ekran koordinatları: sol üst köşe (0, 0), +Y aşağı.
	struct Vector2 {
		float x = 0.0f, y = 0.0f;

		constexpr Vector2() = default;
		constexpr Vector2(float xValue, float yValue) : x(xValue), y(yValue) {}

		static const Vector2 zero, one, up, down, left, right;

		float length() const { return Mathf::sqrt(lengthSquared()); }
		constexpr float lengthSquared() const { return x * x + y * y; }
		// Aynı yönde, boyu 1 olan vektör (sıfır vektörü sıfır kalır).
		Vector2 normalized() const {
			const float len = length();
			return len > Mathf::Epsilon ? Vector2(x / len, y / len) : Vector2();
		}

		static constexpr float dot(const Vector2& a, const Vector2& b) { return a.x * b.x + a.y * b.y; }
		static float distance(const Vector2& a, const Vector2& b) { return Vector2(a.x - b.x, a.y - b.y).length(); }
		static constexpr Vector2 lerp(const Vector2& a, const Vector2& b, float t) {
			const float s = Mathf::clamp01(t);
			return { a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s };
		}

		constexpr Vector2 operator+(const Vector2& other) const { return { x + other.x, y + other.y }; }
		constexpr Vector2 operator-(const Vector2& other) const { return { x - other.x, y - other.y }; }
		constexpr Vector2 operator*(const Vector2& other) const { return { x * other.x, y * other.y }; }
		constexpr Vector2 operator/(const Vector2& other) const { return { x / other.x, y / other.y }; }
		constexpr Vector2 operator*(float value) const { return { x * value, y * value }; }
		constexpr Vector2 operator/(float value) const { return { x / value, y / value }; }
		constexpr Vector2 operator-() const { return { -x, -y }; }
		constexpr Vector2& operator+=(const Vector2& other) { x += other.x; y += other.y; return *this; }
		constexpr Vector2& operator-=(const Vector2& other) { x -= other.x; y -= other.y; return *this; }
		constexpr Vector2& operator*=(float value) { x *= value; y *= value; return *this; }
		constexpr Vector2& operator/=(float value) { x /= value; y /= value; return *this; }
		constexpr bool operator==(const Vector2&) const = default;
	};

	constexpr Vector2 operator*(float value, const Vector2& vector) { return vector * value; }

	inline constexpr Vector2 Vector2::zero{ 0.0f, 0.0f };
	inline constexpr Vector2 Vector2::one{ 1.0f, 1.0f };
	inline constexpr Vector2 Vector2::up{ 0.0f, 1.0f };
	inline constexpr Vector2 Vector2::down{ 0.0f, -1.0f };
	inline constexpr Vector2 Vector2::left{ -1.0f, 0.0f };
	inline constexpr Vector2 Vector2::right{ 1.0f, 0.0f };
}

template<>
struct std::formatter<Catalyst::Vector2> : std::formatter<float> {
	auto format(const Catalyst::Vector2& v, std::format_context& context) const {
		return Catalyst::Detail::formatComponents(static_cast<const std::formatter<float>&>(*this), context, { v.x, v.y });
	}
};
