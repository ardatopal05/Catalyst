#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"

namespace Catalyst {
	// 4x4 dönüşüm matrisi, sütun düzeninde (columns[3] öteleme). Çoğu zaman gerekmez: Transform'un
	// konum/dönüş/ölçek alanları ve fonksiyonları yeterlidir.
	struct CATALYST_API Matrix4 {
		Vector4 columns[4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };

		static const Matrix4 identity;

		static Matrix4 translate(const Vector3& offset);
		static Matrix4 rotate(const Quaternion& rotation);
		static Matrix4 scale(const Vector3& scale);
		// Öteleme * dönüş * ölçek (önce ölçek, sonra dönüş, sonra öteleme).
		static Matrix4 trs(const Vector3& position, const Quaternion& rotation, const Vector3& scale);

		Matrix4 inverse() const;
		Matrix4 transposed() const;
		float determinant() const;

		// Noktayı dönüştürür (öteleme dahil).
		Vector3 multiplyPoint(const Vector3& point) const;
		// Yönü dönüştürür (öteleme yok sayılır).
		Vector3 multiplyVector(const Vector3& vector) const;
		Vector3 getPosition() const { return columns[3].xyz(); }

		Matrix4 operator*(const Matrix4& other) const;
		Vector4 operator*(const Vector4& vector) const;
		Vector4& operator[](int column) { return columns[column]; }
		const Vector4& operator[](int column) const { return columns[column]; }
		bool operator==(const Matrix4&) const = default;
	};

	inline constexpr Matrix4 Matrix4::identity{};
}
