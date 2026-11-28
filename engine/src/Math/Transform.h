#pragma once
#include "Core/Base.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Catalyst {
	// Konum + dönüş (quaternion) + ölçek. Koordinat sistemi: sağ el, Y yukarı, -Z ileri (bkz. docs/conventions.md).
	// Faz 5'te TransformComponent'in verisi olacak.
	struct CATALYST_API Transform {
		glm::vec3 position{ 0.0f };
		glm::quat rotation{ 1.0f, 0.0f, 0.0f, 0.0f };	// birim quaternion (w, x, y, z)
		glm::vec3 scale{ 1.0f };

		// Model matrisi: T * R * S (önce ölçek, sonra dönüş, sonra öteleme).
		glm::mat4 toMatrix() const;

		glm::vec3 forward() const { return rotation * glm::vec3(0.0f, 0.0f, -1.0f); }
		glm::vec3 right() const { return rotation * glm::vec3(1.0f, 0.0f, 0.0f); }
		glm::vec3 up() const { return rotation * glm::vec3(0.0f, 1.0f, 0.0f); }

		// Euler açıları derece cinsinden (x: pitch, y: yaw, z: roll); uygulama sırası Y -> X -> Z (Unity ile aynı).
		void setEulerDegrees(const glm::vec3& degrees);
		glm::vec3 getEulerDegrees() const;

		// -Z ekseni target'a bakacak şekilde döndürür.
		void lookAt(const glm::vec3& target, const glm::vec3& worldUp = { 0.0f, 1.0f, 0.0f });

		// TRS'ye ayrıştırır (eğme/perspektif bileşeni olmayan matrisler için).
		static Transform fromMatrix(const glm::mat4& matrix);
	};
}
