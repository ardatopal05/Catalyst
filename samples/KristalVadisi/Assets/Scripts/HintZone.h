#pragma once
#include <Catalyst/Script.h>
#include "GameManager.h"
#include "PlayerController.h"
#include <string>
using namespace Catalyst;

// Oyuncu bu bölgeye (trigger) girince ekranın altında bir ipucu çıkar. Her oyunda bir kez.
class HintZone : public Behaviour {
public:
	std::string message = "İpucu";

	void onTriggerEnter(Entity other) override {
		if (!other.hasComponent<PlayerController>())
			return;
		GameManager* game = GameManager::find(getScene());
		if (!game || !game->isPlaying() || game->getRun() == m_shownRun)
			return;
		m_shownRun = game->getRun();
		game->showHint(message);
	}

private:
	int m_shownRun = -1;
};
