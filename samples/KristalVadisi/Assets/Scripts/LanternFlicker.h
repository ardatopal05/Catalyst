#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Fenerin ışığı alev gibi titrer (nesnedeki Light'ın yoğunluğu).
class LanternFlicker : public Behaviour {
public:
	CATALYST_MIN(0)
	float baseIntensity = 2.5f;
	CATALYST_RANGE(0, 1)
	float amount = 0.18f;
	CATALYST_MIN(0)
	float speed = 1.0f;

	void onStart() override { m_seed = static_cast<float>(getEntity().getID().getValue() % 1000u) * 0.37f; }

	void onUpdate(Timestep) override {
		Light* light = getComponent<Light>();
		if (!light)
			return;
		const float t = static_cast<float>(Time::getElapsedTime()) * speed + m_seed;
		const float flicker = 0.55f * Mathf::sin(t * 7.3f) + 0.3f * Mathf::sin(t * 13.1f + 1.0f) + 0.15f * Mathf::sin(t * 29.0f + 2.0f);
		light->intensity = baseIntensity * (1.0f + amount * flicker);
	}

private:
	float m_seed = 0.0f;
};
