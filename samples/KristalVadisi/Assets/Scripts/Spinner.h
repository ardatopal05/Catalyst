#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Nesneyi kendi ekseni etrafında sabit hızla döndürür. Fizik adımında döner: Kinematic RigidBody'li bir nesne
// (dönen kütük) yolundakileri iter.
class Spinner : public Behaviour {
public:
	Vector3 axis = Vector3::up;
	CATALYST_RANGE(-360, 360)
	CATALYST_TOOLTIP("Derece/saniye")
	float speed = 70.0f;

	void onFixedUpdate(Timestep ts) override { getTransform().rotate(axis, speed * ts); }
};
