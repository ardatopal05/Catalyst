#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Formatting.h"
#include "Catalyst/Math/Mathf.h"

namespace Catalyst {
	// 3 bileşenli vektör: konum, yön, ölçek. Koordinat sistemi: +X sağ, +Y yukarı, -Z ileri (sağ el).
	struct Vector3 {
		float x = 0.0f, y = 0.0f, z = 0.0f;

		constexpr Vector3() = default;
		constexpr Vector3(float xValue, float yValue, float zValue) : x(xValue), y(yValue), z(zValue) {}
		// Üç bileşeni de aynı değer (ör. eşit ölçek: Vector3(2.0f)).
		constexpr explicit Vector3(float value) : x(value), y(value), z(value) {}

		static const Vector3 zero, one;
		static const Vector3 up, down, right, left;
		static const Vector3 forward, back;		// forward = (0, 0, -1)

		float length() const { return Mathf::sqrt(lengthSquared()); }
		constexpr float lengthSquared() const { return x * x + y * y + z * z; }
		// Aynı yönde, boyu 1 olan vektör (sıfır vektörü sıfır kalır).
		Vector3 normalized() const {
			const float len = length();
			return len > Mathf::Epsilon ? Vector3(x / len, y / len, z / len) : Vector3();
		}
		void normalize() { *this = normalized(); }

		static constexpr float dot(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
		static constexpr Vector3 cross(const Vector3& a, const Vector3& b) {
			return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
		}
		static float distance(const Vector3& a, const Vector3& b) { return Vector3(a.x - b.x, a.y - b.y, a.z - b.z).length(); }
		// a'dan b'ye t oranında (t 0..1'e sıkıştırılır).
		static constexpr Vector3 lerp(const Vector3& a, const Vector3& b, float t) { return lerpUnclamped(a, b, Mathf::clamp01(t)); }
		static constexpr Vector3 lerpUnclamped(const Vector3& a, const Vector3& b, float t) {
			return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
		}
		// current'ı target'a en fazla maxDistance kadar yaklaştırır (sabit hızla hareket).
		static Vector3 moveTowards(const Vector3& current, const Vector3& target, float maxDistance) {
			const Vector3 delta(target.x - current.x, target.y - current.y, target.z - current.z);
			const float len = delta.length();
			if (len <= maxDistance || len < Mathf::Epsilon)
				return target;
			const float s = maxDistance / len;
			return { current.x + delta.x * s, current.y + delta.y * s, current.z + delta.z * s };
		}
		// İki yön arasındaki açı (derece, 0..180).
		static float angle(const Vector3& from, const Vector3& to) {
			const float denominator = Mathf::sqrt(from.lengthSquared() * to.lengthSquared());
			return denominator > Mathf::Epsilon ? Mathf::acos(dot(from, to) / denominator) * Mathf::Rad2Deg : 0.0f;
		}
		// Bileşen bileşen çarpım.
		static constexpr Vector3 scale(const Vector3& a, const Vector3& b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
		// Bileşen bileşen en küçük / en büyük. (İsimler parantez içinde: <windows.h>'ın min/max makroları.)
		static constexpr Vector3(min)(const Vector3& a, const Vector3& b) { return { (Mathf::min)(a.x, b.x), (Mathf::min)(a.y, b.y), (Mathf::min)(a.z, b.z) }; }
		static constexpr Vector3(max)(const Vector3& a, const Vector3& b) { return { (Mathf::max)(a.x, b.x), (Mathf::max)(a.y, b.y), (Mathf::max)(a.z, b.z) }; }
		// vector'ün onNormal doğrultusundaki bileşeni.
		static constexpr Vector3 project(const Vector3& vector, const Vector3& onNormal) {
			const float lengthSquared = onNormal.lengthSquared();
			if (lengthSquared < Mathf::Epsilon * Mathf::Epsilon)
				return {};
			const float s = dot(vector, onNormal) / lengthSquared;
			return { onNormal.x * s, onNormal.y * s, onNormal.z * s };
		}
		// vector'ün normali planeNormal olan düzlem üzerindeki izdüşümü.
		static constexpr Vector3 projectOnPlane(const Vector3& vector, const Vector3& planeNormal) {
			const Vector3 p = project(vector, planeNormal);
			return { vector.x - p.x, vector.y - p.y, vector.z - p.z };
		}
		// Bir yüzeyden yansıyan yön (normal birim vektör olmalı).
		static constexpr Vector3 reflect(const Vector3& direction, const Vector3& normal) {
			const float d = 2.0f * dot(direction, normal);
			return { direction.x - normal.x * d, direction.y - normal.y * d, direction.z - normal.z * d };
		}
		// Boyu en fazla maxLength olacak şekilde kısaltır.
		static Vector3 clampLength(const Vector3& vector, float maxLength) {
			const float lengthSquared = vector.lengthSquared();
			if (lengthSquared <= maxLength * maxLength)
				return vector;
			const float s = maxLength / Mathf::sqrt(lengthSquared);
			return { vector.x * s, vector.y * s, vector.z * s };
		}

		constexpr float& operator[](int index) { return index == 0 ? x : (index == 1 ? y : z); }
		constexpr float operator[](int index) const { return index == 0 ? x : (index == 1 ? y : z); }

		constexpr Vector3 operator+(const Vector3& other) const { return { x + other.x, y + other.y, z + other.z }; }
		constexpr Vector3 operator-(const Vector3& other) const { return { x - other.x, y - other.y, z - other.z }; }
		constexpr Vector3 operator*(float value) const { return { x * value, y * value, z * value }; }
		constexpr Vector3 operator/(float value) const { return { x / value, y / value, z / value }; }
		constexpr Vector3 operator-() const { return { -x, -y, -z }; }
		constexpr Vector3& operator+=(const Vector3& other) { x += other.x; y += other.y; z += other.z; return *this; }
		constexpr Vector3& operator-=(const Vector3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
		constexpr Vector3& operator*=(float value) { x *= value; y *= value; z *= value; return *this; }
		constexpr Vector3& operator/=(float value) { x /= value; y /= value; z /= value; return *this; }
		constexpr bool operator==(const Vector3&) const = default;
	};

	constexpr Vector3 operator*(float value, const Vector3& vector) { return vector * value; }

	inline constexpr Vector3 Vector3::zero{ 0.0f, 0.0f, 0.0f };
	inline constexpr Vector3 Vector3::one{ 1.0f, 1.0f, 1.0f };
	inline constexpr Vector3 Vector3::up{ 0.0f, 1.0f, 0.0f };
	inline constexpr Vector3 Vector3::down{ 0.0f, -1.0f, 0.0f };
	inline constexpr Vector3 Vector3::right{ 1.0f, 0.0f, 0.0f };
	inline constexpr Vector3 Vector3::left{ -1.0f, 0.0f, 0.0f };
	inline constexpr Vector3 Vector3::forward{ 0.0f, 0.0f, -1.0f };
	inline constexpr Vector3 Vector3::back{ 0.0f, 0.0f, 1.0f };
}

template<>
struct std::formatter<Catalyst::Vector3> : std::formatter<float> {
	auto format(const Catalyst::Vector3& v, std::format_context& context) const {
		return Catalyst::Detail::formatComponents(static_cast<const std::formatter<float>&>(*this), context, { v.x, v.y, v.z });
	}
};
