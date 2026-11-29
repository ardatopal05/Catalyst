#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"

namespace Catalyst {
	// 4x4 dönüşüm matrisi, sütun düzeninde (columns[3] öteleme). Çoğu zaman gerekmez: Transform'un
	// konum/dönüş/ölçek alanları ve fonksiyonları yeterlidir.
	struct Matrix4 {
		// Sınıfın tamamı dışa açılmaz (başlıktaki inline/constexpr üyeler her modülde derlenir); yalnızca motorda
		// tanımlı fonksiyonlar CATALYST_API ile.
		Vector4 columns[4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };

		static const Matrix4 identity;

		CATALYST_API static Matrix4 translate(const Vector3& offset);
		CATALYST_API static Matrix4 rotate(const Quaternion& rotation);
		CATALYST_API static Matrix4 scale(const Vector3& scale);
		// Öteleme * dönüş * ölçek (önce ölçek, sonra dönüş, sonra öteleme).
		CATALYST_API static Matrix4 trs(const Vector3& position, const Quaternion& rotation, const Vector3& scale);

		CATALYST_API Matrix4 inverse() const;
		CATALYST_API Matrix4 transposed() const;
		CATALYST_API float determinant() const;

		// Noktayı dönüştürür (öteleme dahil).
		CATALYST_API Vector3 multiplyPoint(const Vector3& point) const;
		// Yönü dönüştürür (öteleme yok sayılır).
		CATALYST_API Vector3 multiplyVector(const Vector3& vector) const;
		Vector3 getPosition() const { return columns[3].xyz(); }

		CATALYST_API Matrix4 operator*(const Matrix4& other) const;
		Vector4 operator*(const Vector4& vector) const;
		Vector4& operator[](int column) { return columns[column]; }
		const Vector4& operator[](int column) const { return columns[column]; }
		bool operator==(const Matrix4&) const = default;
	};

	inline constexpr Matrix4 Matrix4::identity{};
}
