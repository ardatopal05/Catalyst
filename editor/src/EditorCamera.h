#pragma once
#include <Catalyst.h>

namespace Catalyst::Editor {
	// Scene görünümünün kamerası (roadmap 7.4). Unity kullanıcısının elinin alıştığı kontroller:
	//   sağ tık + fare: etrafa bak, sağ tık + WASD/QE: uç (Shift hızlı, tekerlek hızı değiştirir)
	//   Alt + sol tık: odak noktasının etrafında dön, orta tık: kaydır, tekerlek: yakınlaş/uzaklaş
	//   F (EditorLayer): seçili nesneye odaklan
	// Kamera bir odak noktası (pivot) ve ona uzaklıkla tutulur; uçarken pivot kameranın önünde kalır.
	class EditorCamera {
	public:
		EditorCamera();

		// hovered: fare görünümün üstünde (yeni bir hareket ancak o zaman başlar; başlamış hareket fare dışarı çıksa da
		// bırakılana kadar sürer). Kamera hareket ettiyse true.
		bool update(float deltaTime, bool hovered);
		// center etrafındaki radius yarıçaplı küre görünecek şekilde (kısa bir animasyonla) yaklaşır.
		void focus(const Vector3& center, float radius);
		void lookAt(const Vector3& position, const Vector3& target);

		const Transform& getTransform() const { return m_transform; }
		bool isControlling() const { return m_mode != Mode::None; }
		const Vector3& getPivot() const { return m_pivot; }

		Camera settings;		// görüş açısı, yakın/uzak düzlem
		float moveSpeed = 5.0f;	// birim/sn (uçarken)
	private:
		enum class Mode : uint8_t { None, Fly, Orbit, Pan };
		void applyRotation();
		Vector3 forward() const;
		void setMode(Mode mode);

		Transform m_transform;
		float m_yaw = 0.0f, m_pitch = 0.0f;		// derece
		Vector3 m_pivot;
		float m_distance = 10.0f;
		Mode m_mode = Mode::None;
		int m_skipFrames = 0;
		// Odaklanma animasyonu
		bool m_animating = false;
		Vector3 m_targetPivot;
		float m_targetDistance = 10.0f;
	};
}
