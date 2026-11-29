#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Nesneyi bir eksen etrafında sabit hızla döndürür. Çocukları da onunla birlikte döner.
class Rotator : public Behaviour {
public:
	float speed = 90.0f;		// derece/saniye
	Vector3 axis = Vector3::up;

	void onStart() override {
		Debug::log("Rotator başladı: {} ({} derece/saniye)", getEntity().getName(), speed);
	}

	void onUpdate(Timestep ts) override {
		getTransform().rotate(axis, speed * ts);
	}
};
