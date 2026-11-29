#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Aynı entity'deki ışığın parlaklığını nabız gibi artırıp azaltır.
class LightPulse : public Behaviour {
public:
	float minimum = 0.4f;	// en sönük hali, ışığın kendi yoğunluğuna oranla
	float speed = 3.0f;		// nabız hızı

	void onStart() override {
		if (Light* light = getComponent<Light>())
			m_brightest = light->intensity;
		else
			Debug::warning("LightPulse: '{}' üzerinde Light yok.", getEntity().getName());
	}

	void onUpdate(Timestep ts) override {
		Light* light = getComponent<Light>();
		if (!light)
			return;
		m_time += ts;
		const float wave = 0.5f + 0.5f * Mathf::sin(m_time * speed);	// 0..1
		light->intensity = m_brightest * Mathf::lerp(minimum, 1.0f, wave);
		Debug::drawSphere(getTransform().getWorldPosition(), 0.12f, light->color);	// ışığın yeri (Scene görünümünde)
	}
private:
	float m_brightest = 1.0f;
	float m_time = 0.0f;
};
