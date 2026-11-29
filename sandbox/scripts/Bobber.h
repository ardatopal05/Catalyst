#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Nesneyi başladığı yerin etrafında yukarı aşağı yumuşakça sallar.
class Bobber : public Behaviour {
public:
	float height = 0.25f;	// en yüksek noktanın başlangıca uzaklığı (birim)
	float speed = 2.0f;		// salınım hızı

	void onStart() override {
		m_start = getTransform().position;
	}

	void onUpdate(Timestep ts) override {
		m_time += ts;
		getTransform().position = m_start + Vector3::up * Mathf::sin(m_time * speed) * height;
	}
private:
	Vector3 m_start;
	float m_time = 0.0f;
};
