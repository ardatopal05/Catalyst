#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Matrix4.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>

namespace Catalyst {
	class Scene;

	// rotate / translate hangi eksenlere göre yapılsın.
	enum class Space : uint8_t {
		Self,	// nesnenin kendi eksenleri (varsayılan)
		World,	// dünyanın eksenleri
	};

	// Konum, dönüş ve ölçek. Her entity'de vardır: getTransform().
	//
	// position / rotation / scale parent'a göredir (parent yoksa dünyaya göre); Inspector'da görünen değerler bunlardır
	// ve doğrudan değiştirilebilir. Dünyadaki değerler için getWorldPosition() vb. Yönler (forward/right/up) dünyadadır.
	//
	//   getTransform().rotate(Vector3::up, 90.0f * ts);       // Y ekseni etrafında saniyede 90 derece
	//   getTransform().translate(Vector3::forward * 2.0f * ts); // baktığı yöne doğru saniyede 2 birim
	//   getTransform().lookAt(target);                          // hedefe bak
	class CATALYST_API Transform {
	public:
		Vector3 position = Vector3::zero;
		Quaternion rotation = Quaternion::identity;
		Vector3 scale = Vector3::one;

		Transform() = default;
		explicit Transform(const Vector3& initialPosition, const Quaternion& initialRotation = Quaternion::identity,
			const Vector3& initialScale = Vector3::one);
		// Yalnızca konum, dönüş ve ölçek kopyalanır; Transform'un hangi entity'ye ait olduğu değişmez.
		Transform(const Transform& other);
		Transform& operator=(const Transform& other);

		// Euler açıları (derece): x eğim, y sapma, z yuvarlanma. Parent'a göre.
		Vector3 getEulerAngles() const;
		void setEulerAngles(const Vector3& degrees);

		// offset kadar taşır. Space::Self: nesnenin kendi eksenlerine göre (Vector3::forward baktığı yön).
		void translate(const Vector3& offset, Space space = Space::Self);
		// axis etrafında degrees kadar döndürür.
		void rotate(const Vector3& axis, float degrees, Space space = Space::Self);
		// Euler açılarıyla (derece) döndürür: önce z, sonra x, sonra y.
		void rotate(const Vector3& eulerDegrees, Space space = Space::Self);
		// İleri yönünü dünyadaki target noktasına çevirir; worldUp mümkün olduğunca yukarıda kalır.
		void lookAt(const Vector3& target, const Vector3& worldUp = Vector3::up);

		// Dünyadaki yönler (boyları 1).
		Vector3 forward() const;
		Vector3 right() const;
		Vector3 up() const;

		Vector3 getWorldPosition() const;
		void setWorldPosition(const Vector3& worldPosition);
		Quaternion getWorldRotation() const;
		void setWorldRotation(const Quaternion& worldRotation);
		// Parent'ların ölçekleri dahil (döndürülmüş, eşit olmayan ölçekli parent'larda yaklaşık).
		Vector3 getWorldScale() const;

		// Nesnenin yerel uzayındaki bir noktayı/yönü dünyaya çevirir (ve tersi).
		Vector3 transformPoint(const Vector3& localPoint) const;
		Vector3 inverseTransformPoint(const Vector3& worldPoint) const;
		Vector3 transformDirection(const Vector3& localDirection) const;
		Vector3 inverseTransformDirection(const Vector3& worldDirection) const;

		Matrix4 getLocalMatrix() const;
		Matrix4 getWorldMatrix() const;
		// Parent'ın dünya matrisi (parent yoksa birim matris).
		Matrix4 getParentWorldMatrix() const;

		// Konum, dönüş ve ölçeğe ayırır (eğme içermeyen matrisler için).
		static Transform fromMatrix(const Matrix4& matrix);
	private:
		friend class Scene;
		friend class SceneHost;
		Entity getOwner() const;
		Quaternion getParentWorldRotation() const;

		// Ait olduğu entity (sahnedeki Transform'lar için; tek başına bir Transform'da boş).
		Scene* m_scene = nullptr;
		uint32_t m_entity = 0xFFFFFFFFu;
	};

	template<>
	struct Detail::ComponentIdOf<Transform> {
		static constexpr ComponentId value = ComponentId::Transform;
	};
}
