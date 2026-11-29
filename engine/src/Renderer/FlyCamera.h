#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Transform.h"

#include <glm/glm.hpp>

namespace Catalyst {
	// Debug fly kamerası (roadmap 3.2): sağ tık basılıyken fareyle bakış + WASD ile hareket (Q/E aşağı/yukarı,
	// Shift hızlı), sağ tık basılıyken tekerlek hızı değiştirir. Faz 7'de editör kamerasına evrilecek.
	class CATALYST_API FlyCamera {
	public:
		Transform transform;
		float moveSpeed = 4.0f;			// birim/sn
		float lookSensitivity = 0.12f;	// derece/piksel
		float fastMultiplier = 4.0f;

		// inputEnabled: kamera bu frame girdi alabilir mi (ör. sahne görünümü fare altında). Sağ tık bir kez
		// yakalandıktan sonra bırakılana kadar kamera kontrolü sürer. Kamera hareket ettiyse true döner.
		bool update(float deltaTime, bool inputEnabled);

		// Kamerayı target'a bakacak şekilde konumlandırır (yaw/pitch güncellenir).
		void lookAt(const glm::vec3& position, const glm::vec3& target);

		bool isControlling() const { return m_controlling; }
		float getYaw() const { return m_yaw; }
		float getPitch() const { return m_pitch; }
	private:
		void applyRotation();

		float m_yaw = 0.0f;		// derece, Y ekseni etrafında (0: -Z'ye bakar)
		float m_pitch = 0.0f;	// derece, [-89, 89]
		bool m_controlling = false;
		int m_skipDeltaFrames = 0;
	};
}
