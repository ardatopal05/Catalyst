#pragma once
#include <Catalyst/Script.h>
#include "PlayerController.h"
#include <format>
using namespace Catalyst;

// Geliştirici bilgisi: F3 ile açılıp kapanır. Köşede FPS ve oyuncunun durumu yazar; sahnede oyuncunun yer kontrolü ve
// hızı çizgilerle görünür (Debug::draw...: yalnızca editörde ve geliştirme sürümünde çizilir).
class DebugOverlay : public Behaviour {
public:
	Entity label;		// UIText
	Entity player;

	void onUpdate(Timestep) override {
		if (Input::isKeyDown(Key::F3))
			m_visible = !m_visible;
		if (label)
			label.setActive(m_visible);
		if (!m_visible)
			return;
		const float frame = Time::getUnscaledDeltaTime();
		m_frameTime = Mathf::lerp(m_frameTime, frame, 0.05f);
		const PlayerController* controller = player ? player.getComponent<PlayerController>() : nullptr;
		if (UIText* text = label ? label.getComponent<UIText>() : nullptr) {
			text->text = std::format("{:.0f} FPS   {:.2f} ms\nZaman ölçeği: {:.1f}\nOyuncu: {:.1f} m/sn, {}", m_frameTime > 0.0f ? 1.0f / m_frameTime : 0.0f,
				m_frameTime * 1000.0f, Time::getTimeScale(), controller ? controller->getSpeed() : 0.0f,
				controller && controller->isGrounded() ? "yerde" : "havada");
		}
		if (!controller)
			return;
		const Vector3 feet = player.getTransform().position;
		Debug::drawSphere(feet + Vector3(0.0f, 0.45f, 0.0f), 0.3f, controller->isGrounded() ? Color::green : Color::red);
		if (const RigidBody* body = player.getComponent<RigidBody>())
			Debug::drawArrow(feet + Vector3(0.0f, 0.5f, 0.0f), feet + Vector3(0.0f, 0.5f, 0.0f) + body->getVelocity() * 0.3f, Color::yellow);
	}

private:
	bool m_visible = false;
	float m_frameTime = 1.0f / 60.0f;
};
