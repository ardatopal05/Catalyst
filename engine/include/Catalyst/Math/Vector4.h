#pragma once
#include "Catalyst/Math/Formatting.h"
#include "Catalyst/Math/Vector3.h"

namespace Catalyst {
	// 4 bileşenli vektör (Matrix4'ün sütunları, homojen koordinatlar).
	struct Vector4 {
		float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;

		constexpr Vector4() = default;
		constexpr Vector4(float xValue, float yValue, float zValue, float wValue) : x(xValue), y(yValue), z(zValue), w(wValue) {}
		constexpr Vector4(const Vector3& xyz, float wValue) : x(xyz.x), y(xyz.y), z(xyz.z), w(wValue) {}

		static const Vector4 zero, one;

		constexpr Vector3 xyz() const { return { x, y, z }; }
		float length() const { return Mathf::sqrt(lengthSquared()); }
		constexpr float lengthSquared() const { return x * x + y * y + z * z + w * w; }
		static constexpr float dot(const Vector4& a, const Vector4& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
		static constexpr Vector4 lerp(const Vector4& a, const Vector4& b, float t) {
			const float s = Mathf::clamp01(t);
			return { a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, a.z + (b.z - a.z) * s, a.w + (b.w - a.w) * s };
		}

		constexpr float& operator[](int index) { return index == 0 ? x : (index == 1 ? y : (index == 2 ? z : w)); }
		constexpr float operator[](int index) const { return index == 0 ? x : (index == 1 ? y : (index == 2 ? z : w)); }

		constexpr Vector4 operator+(const Vector4& other) const { return { x + other.x, y + other.y, z + other.z, w + other.w }; }
		constexpr Vector4 operator-(const Vector4& other) const { return { x - other.x, y - other.y, z - other.z, w - other.w }; }
		constexpr Vector4 operator*(float value) const { return { x * value, y * value, z * value, w * value }; }
		constexpr Vector4 operator/(float value) const { return { x / value, y / value, z / value, w / value }; }
		constexpr Vector4 operator-() const { return { -x, -y, -z, -w }; }
		constexpr bool operator==(const Vector4&) const = default;
	};

	constexpr Vector4 operator*(float value, const Vector4& vector) { return vector * value; }

	inline constexpr Vector4 Vector4::zero{ 0.0f, 0.0f, 0.0f, 0.0f };
	inline constexpr Vector4 Vector4::one{ 1.0f, 1.0f, 1.0f, 1.0f };
}

template<>
struct std::formatter<Catalyst::Vector4> : std::formatter<float> {
	auto format(const Catalyst::Vector4& v, std::format_context& context) const {
		return Catalyst::Detail::formatComponents(static_cast<const std::formatter<float>&>(*this), context, { v.x, v.y, v.z, v.w });
	}
};
