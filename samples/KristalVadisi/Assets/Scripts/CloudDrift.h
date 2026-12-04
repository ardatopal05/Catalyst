#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Bulut: adanın çevresinde (dünyanın Y ekseni etrafında) yavaşça döner ve hafifçe inip çıkar.
class CloudDrift : public Behaviour {
public:
	CATALYST_TOOLTIP("Derece/saniye")
	float speed = 1.2f;
	float bobHeight = 0.4f;

	void onStart() override {
		const Vector3 position = getTransform().position;
		m_radius = Mathf::sqrt(position.x * position.x + position.z * position.z);
		m_angle = Mathf::atan2(position.z, position.x);
		m_height = position.y;
	}

	void onUpdate(Timestep ts) override {
		m_angle += speed * Mathf::Deg2Rad * ts;
		const float bob = Mathf::sin(static_cast<float>(Time::getElapsedTime()) * 0.4f + m_angle * 3.0f) * bobHeight;
		getTransform().position = Vector3(Mathf::cos(m_angle) * m_radius, m_height + bob, Mathf::sin(m_angle) * m_radius);
	}

private:
	float m_radius = 0.0f;
	float m_angle = 0.0f;
	float m_height = 0.0f;
};
