#pragma once
#include <Catalyst/Script.h>
#include "GameManager.h"
#include "PlayerController.h"
using namespace Catalyst;

// Toplanabilir kristal. Yerinde döner ve süzülür; oyuncu değince (trigger) ses çalar, parçalara ayrılır ve "+1" yazısı
// çıkar (ikisi de prefab), oyun yöneticisine bildirir ve kaybolur. Yeni oyunda oyun yöneticisi yeniden gösterir.
class Crystal : public Behaviour {
public:
	AudioClip pickupSound;
	Prefab burstEffect;		// parçalanma efekti
	Prefab scorePopup;		// "+1" yazısı
	Entity visual;			// dönen model
	CATALYST_RANGE(0, 360)
	CATALYST_TOOLTIP("Derece/saniye")
	float spinSpeed = 90.0f;
	// Süzülme: 1.2 saniyede 0.25 metre yükselir, sonra iner (PingPong).
	AnimationCurve bob = AnimationCurve::easeInOut(0.0f, 0.0f, 1.2f, 0.25f);

	void onStart() override {
		bob.wrapMode = CurveWrapMode::PingPong;
		m_baseHeight = getTransform().position.y;
		m_phase = getTransform().position.x * 0.37f + getTransform().position.z * 0.21f;	// hepsi aynı anda inip çıkmasın
	}

	void onUpdate(Timestep ts) override {
		getTransform().position.y = m_baseHeight + bob.evaluate(Time::getElapsedTime() + m_phase);
		if (visual)
			visual.getTransform().rotate(Vector3::up, spinSpeed * ts);
	}

	void onTriggerEnter(Entity other) override {
		if (!other.hasComponent<PlayerController>())
			return;
		GameManager* game = GameManager::find(getScene());
		if (!game || !game->isPlaying())
			return;
		const Vector3 position = getTransform().getWorldPosition();
		Audio::playClipAtPoint(pickupSound, position);
		if (burstEffect)
			getScene().instantiate(burstEffect, position);
		if (scorePopup)
			getScene().instantiate(scorePopup, position + Vector3(0.0f, 0.7f, 0.0f));
		game->collectCrystal(position);
		getEntity().setActive(false);
	}

private:
	float m_baseHeight = 0.0f;
	float m_phase = 0.0f;
};
