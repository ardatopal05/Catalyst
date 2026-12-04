#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// İki nokta arasında gidip gelen platform. Nesnede Kinematic bir RigidBody olmalı: fizik onu itmez, o üstündekileri
// taşır. Üstündeki oyuncu platformla birlikte gider (PlayerController platformun hızını kendi hızına ekler).
class MovingPlatform : public Behaviour {
public:
	CATALYST_TOOLTIP("Başladığı yere göre gideceği nokta (metre)")
	Vector3 offset{ 6.0f, 0.0f, 0.0f };
	CATALYST_MIN(0.1)
	CATALYST_TOOLTIP("Bir yönde yolculuk (saniye)")
	float travelTime = 3.0f;
	CATALYST_MIN(0)
	CATALYST_TOOLTIP("Uçlarda bekleme (saniye)")
	float waitTime = 1.0f;
	// Yolculuğun hız eğrisi: yavaş kalkar, yavaş durur.
	AnimationCurve ease = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 1.0f);

	Vector3 getVelocity() const { return m_velocity; }

	void onStart() override { m_start = getTransform().position; }

	// Fizik adımında: gövde her adımda yeni yerine "sürülür" ve yoldakileri iter.
	void onFixedUpdate(Timestep ts) override {
		m_time += ts;
		const float t = Mathf::repeat(m_time, 2.0f * (travelTime + waitTime));
		float progress = 0.0f;
		if (t < waitTime)
			progress = 0.0f;
		else if (t < waitTime + travelTime)
			progress = (t - waitTime) / travelTime;
		else if (t < 2.0f * waitTime + travelTime)
			progress = 1.0f;
		else
			progress = 1.0f - (t - 2.0f * waitTime - travelTime) / travelTime;
		const Vector3 next = m_start + offset * ease.evaluate(progress);
		m_velocity = ts > 0.0f ? (next - getTransform().position) / ts : Vector3::zero;
		getTransform().position = next;
	}

private:
	Vector3 m_start;
	Vector3 m_velocity;
	float m_time = 0.0f;
};
