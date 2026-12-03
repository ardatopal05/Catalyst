#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Formatting.h"
#include "Catalyst/Math/Vector3.h"

namespace Catalyst {
	// Dönüş. Doğrudan bileşenleriyle uğraşmak gerekmez: Quaternion::euler, angleAxis, lookRotation ile oluşturulur,
	// `a * b` ile birleştirilir (önce b, sonra a uygulanır), `rotation * vector` ile bir vektörü döndürür.
	// Açılar derecedir.
	struct Quaternion {
		// Sınıfın tamamı dışa açılmaz (başlıktaki inline/constexpr üyeler her modülde derlenir); yalnızca motorda
		// tanımlı fonksiyonlar CATALYST_API ile.
		float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;

		constexpr Quaternion() = default;
		constexpr Quaternion(float xValue, float yValue, float zValue, float wValue) : x(xValue), y(yValue), z(zValue), w(wValue) {}

		static const Quaternion identity;	// dönüş yok

		// axis etrafında degrees kadar (sağ el kuralı: eksen size bakarken saat yönünün tersi).
		CATALYST_API static Quaternion angleAxis(float degrees, const Vector3& axis);
		// Euler açıları (derece): x eğim (pitch), y sapma (yaw), z yuvarlanma (roll). Uygulama sırası: önce z, sonra x, sonra y.
		CATALYST_API static Quaternion euler(float xDegrees, float yDegrees, float zDegrees);
		static Quaternion euler(const Vector3& degrees) { return euler(degrees.x, degrees.y, degrees.z); }
		// İleri yönü (-Z) forward'a bakan dönüş; up mümkün olduğunca yukarıda kalır.
		CATALYST_API static Quaternion lookRotation(const Vector3& forward, const Vector3& up = Vector3::up);
		// from yönünü to yönüne çeviren en kısa dönüş.
		CATALYST_API static Quaternion fromToRotation(const Vector3& from, const Vector3& to);
		// Küresel ara değer (t 0..1'e sıkıştırılır).
		CATALYST_API static Quaternion slerp(const Quaternion& a, const Quaternion& b, float t);
		// from'u to'ya en fazla maxDegrees kadar döndürür (sabit açısal hızla dönmek için).
		CATALYST_API static Quaternion rotateTowards(const Quaternion& from, const Quaternion& to, float maxDegrees);
		CATALYST_API static Quaternion inverse(const Quaternion& rotation);
		// İki dönüş arasındaki açı (derece).
		CATALYST_API static float angle(const Quaternion& a, const Quaternion& b);
		static constexpr float dot(const Quaternion& a, const Quaternion& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

		// Euler açıları (derece, her biri -180..180); euler()'in tersi.
		CATALYST_API Vector3 getEulerAngles() const;
		CATALYST_API Quaternion normalized() const;

		// Önce other, sonra bu dönüş.
		constexpr Quaternion operator*(const Quaternion& other) const {
			return {
				w * other.x + x * other.w + y * other.z - z * other.y,
				w * other.y - x * other.z + y * other.w + z * other.x,
				w * other.z + x * other.y - y * other.x + z * other.w,
				w * other.w - x * other.x - y * other.y - z * other.z,
			};
		}
		// Vektörü döndürür.
		constexpr Vector3 operator*(const Vector3& vector) const {
			const Vector3 axis(x, y, z);
			const Vector3 t = Vector3::cross(axis, vector) * 2.0f;
			return vector + t * w + Vector3::cross(axis, t);
		}
		constexpr Quaternion& operator*=(const Quaternion& other) { return *this = *this * other; }
		constexpr bool operator==(const Quaternion&) const = default;
	};

	inline constexpr Quaternion Quaternion::identity{ 0.0f, 0.0f, 0.0f, 1.0f };
}

template<>
struct std::formatter<Catalyst::Quaternion> : std::formatter<float> {
	auto format(const Catalyst::Quaternion& q, std::format_context& context) const {
		return Catalyst::Detail::formatComponents(static_cast<const std::formatter<float>&>(*this), context, { q.x, q.y, q.z, q.w });
	}
};
