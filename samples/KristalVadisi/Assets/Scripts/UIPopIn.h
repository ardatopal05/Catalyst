#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Bir arayüz öğesi (pencere, kart) her görünür olduğunda küçükten büyüyerek "açılır".
class UIPopIn : public Behaviour {
public:
	AnimationCurve scale{ { 0.0f, 0.82f }, { 0.16f, 1.04f }, { 0.3f, 1.0f } };

	void onUpdate(Timestep) override {
		// Script yalnızca nesne etkinken çalışır: bir frame atlandıysa nesne yeniden açılmıştır.
		if (Time::getFrameCount() > m_lastFrame + 1)
			m_time = 0.0f;
		m_lastFrame = Time::getFrameCount();
		m_time += Time::getUnscaledDeltaTime();
		if (RectTransform* rect = getComponent<RectTransform>()) {
			const float value = scale.evaluate(m_time);
			rect->scale = Vector2(value, value);
		}
	}

private:
	float m_time = 0.0f;
	uint64_t m_lastFrame = 0;
};
