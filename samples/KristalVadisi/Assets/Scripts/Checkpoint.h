#pragma once
#include <Catalyst/Script.h>
#include "GameManager.h"
#include "PlayerController.h"
using namespace Catalyst;

// Kontrol noktası (bayrak). Oyuncu içinden geçince (trigger) düşerse buradan devam eder; bayrağın rengi değişir.
// Renk değişimi yalnızca bu bayrağı etkilesin diye materyalin bir kopyası kullanılır (Material::clone).
class Checkpoint : public Behaviour {
public:
	Entity flag;			// bayrağın kumaşı (MeshRenderer)
	Color idleColor{ 0.72f, 0.76f, 0.82f, 1.0f };
	Color activeColor{ 1.0f, 0.55f, 0.18f, 1.0f };
	CATALYST_TOOLTIP("Buradan devam edince oyuncunun baktığı yön (derece; 180: -Z)")
	float respawnYaw = 180.0f;

	void onStart() override {
		if (MeshRenderer* renderer = flag ? flag.getComponent<MeshRenderer>() : nullptr) {
			if (!renderer->materials.empty()) {
				renderer->materials[0] = renderer->materials[0].clone();
				m_material = renderer->materials[0];
			}
		}
		setReached(false);
	}

	void onUpdate(Timestep) override {
		// Yeni oyun başladıysa bayrak iner.
		if (m_reached) {
			const GameManager* game = GameManager::find(getScene());
			if (game && game->getRun() != m_run)
				setReached(false);
		}
		// Bayrak rüzgârda sallanır (ulaşılınca daha canlı).
		if (flag) {
			const float wave = Mathf::sin(static_cast<float>(Time::getElapsedTime()) * (m_reached ? 4.0f : 2.0f)) * (m_reached ? 14.0f : 6.0f);
			flag.getTransform().rotation = Quaternion::euler(0.0f, wave, 0.0f);
		}
	}

	void onTriggerEnter(Entity other) override {
		if (m_reached || !other.hasComponent<PlayerController>())
			return;
		GameManager* game = GameManager::find(getScene());
		if (!game || !game->isPlaying())
			return;
		m_run = game->getRun();
		setReached(true);
		game->reachCheckpoint(getTransform().getWorldPosition() + Vector3(0.0f, 0.2f, 0.0f), respawnYaw);
	}

private:
	void setReached(bool reached) {
		m_reached = reached;
		if (m_material)
			m_material.setColor(reached ? activeColor : idleColor);
	}

	Material m_material;
	bool m_reached = false;
	int m_run = 0;
};
