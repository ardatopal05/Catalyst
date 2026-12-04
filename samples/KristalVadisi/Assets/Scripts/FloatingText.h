#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Dünyada yükselip kaybolan yazı ("+1"): sahnede duran bir canvas (WorldSpace). Hep kameraya döner (billboard), büyüyerek
// belirir, yükselir, solar; süresi bitince kendini siler.
class FloatingText : public Behaviour {
public:
	CATALYST_MIN(0.1)
	float lifetime = 1.1f;
	float riseSpeed = 1.6f;
	AnimationCurve grow{ { 0.0f, 0.4f }, { 0.12f, 1.25f }, { 0.25f, 1.0f } };

	void onStart() override { m_scale = getTransform().scale; }

	void onUpdate(Timestep ts) override {
		m_time += ts;
		const float life = Mathf::clamp01(m_time / lifetime);
		getTransform().position.y += riseSpeed * (1.0f - life) * ts;
		getTransform().scale = m_scale * grow.evaluate(m_time);
		// Kameraya dön: canvas'ın önü (+Z) kameraya baksın; kameranın dönüşünü almak yeterli.
		for (Entity camera : getScene().findEntitiesWith<Camera>()) {
			if (camera.getComponent<Camera>()->primary) {
				getTransform().setWorldRotation(camera.getTransform().getWorldRotation());
				break;
			}
		}
		const float alpha = 1.0f - Mathf::smoothStep(0.0f, 1.0f, (life - 0.55f) / 0.45f);
		for (Entity child : getEntity().getChildren()) {
			if (UIText* text = child.getComponent<UIText>()) {
				text->color.a = alpha;
				text->outlineColor.a = alpha;
			}
		}
		if (m_time >= lifetime)
			getScene().destroy(getEntity());
	}

private:
	Vector3 m_scale = Vector3::one;
	float m_time = 0.0f;
};
