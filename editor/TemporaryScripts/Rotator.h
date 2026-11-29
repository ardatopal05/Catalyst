#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// GEÇİCİ (roadmap 7 bitti kriteri): projelerin kendi script'leri Faz 8'de (GameModule DLL) derlenip editöre yüklenecek.
// O zamana kadar editörde Play'de çalışabilen örnek bir Behaviour; Inspector'dan "Bileşen ekle > Rotator".
//
// Nesneyi bir eksen etrafında sabit hızla döndürür. Çocukları da onunla birlikte döner.
class Rotator : public Behaviour {
public:
	CATALYST_TOOLTIP("Derece/saniye")
	float speed = 90.0f;
	Vector3 axis = Vector3::up;

	void onUpdate(Timestep ts) override {
		getTransform().rotate(axis, speed * ts);
	}
};
