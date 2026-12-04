#pragma once
#include <Catalyst/Script.h>
#include "GameManager.h"
#include "PlayerController.h"
using namespace Catalyst;

// Adaların altındaki boşluk (büyük bir trigger). Düşen oyuncu buraya girince bir canı gider ve son kontrol noktasından
// devam eder.
class KillZone : public Behaviour {
public:
	void onTriggerEnter(Entity other) override {
		if (!other.hasComponent<PlayerController>())
			return;
		if (GameManager* game = GameManager::find(getScene()))
			game->playerFell();
	}
};
