#pragma once
#include <Catalyst/Script.h>
#include "PlayerController.h"
using namespace Catalyst;

// Zıplatan mantar. Üstündeki trigger'a giren oyuncu yukarı fırlar; mantar ezilip geri sıçrar (AnimationCurve).
class BouncePad : public Behaviour {
public:
	CATALYST_MIN(0)
	CATALYST_TOOLTIP("Fırlatma hızı (m/sn): 17 yaklaşık 7 metre yükseltir")
	float launchSpeed = 17.0f;
	AudioClip bounceSound;
	Entity visual;		// ezilen model
	// Dikey ölçek: önce ezilir, sonra uzar, sonra oturur.
	AnimationCurve squash{ { 0.0f, 1.0f }, { 0.07f, 0.62f }, { 0.22f, 1.18f }, { 0.4f, 1.0f } };

	void onStart() override {
		if (visual)
			m_scale = visual.getTransform().scale;
	}

	void onTriggerEnter(Entity other) override {
		PlayerController* player = other.getComponent<PlayerController>();
		if (!player)
			return;
		player->bounce(launchSpeed);
		Audio::playClipAtPoint(bounceSound, getTransform().getWorldPosition());
		m_time = 0.0f;
	}

	void onUpdate(Timestep ts) override {
		m_time += ts;
		if (!visual)
			return;
		const float y = squash.evaluate(m_time);
		const float side = 1.0f + (1.0f - y) * 0.45f;	// ezilince yanlara yayılır
		visual.getTransform().scale = Vector3(m_scale.x * side, m_scale.y * y, m_scale.z * side);
	}

private:
	Vector3 m_scale = Vector3::one;
	float m_time = 10.0f;
};
