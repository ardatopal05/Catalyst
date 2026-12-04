#pragma once
#include <Catalyst/Script.h>
#include "GameManager.h"
#include "PlayerController.h"
using namespace Catalyst;

// Değince can götüren engel (dönen kütük). Collider'ı trigger değil: oyuncu çarpar, geri savrulur ve bir canı gider.
// Savrulduktan sonra kısa bir süre hasar almaz (yanıp söner).
class Hazard : public Behaviour {
public:
	void onCollisionEnter(const Collision& collision) override { hit(collision); }
	void onCollisionStay(const Collision& collision) override { hit(collision); }

private:
	void hit(const Collision& collision) {
		if (!collision.other.hasComponent<PlayerController>())
			return;
		if (GameManager* game = GameManager::find(getScene()))
			game->damagePlayer(collision.point);
	}
};
