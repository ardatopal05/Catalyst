#pragma once
#include <Catalyst/Script.h>
#include "PlayerController.h"
using namespace Catalyst;

// Kamera. Menüdeyken adanın etrafında yavaşça döner; oyunda oyuncuyu arkasından izler.
// Döndürmek: sağ fare tuşuyla sürükle, Look action'ı (sağ çubuk, Q/E). Tekerlek yakınlaştırır.
// Kamerayla oyuncu arasına arazi girerse kamera öne gelir (ışın atılır).
class CameraRig : public Behaviour {
public:
	Entity target;				// izlenen oyuncu
	CATALYST_MIN(1)
	float distance = 5.5f;
	CATALYST_RANGE(-20, 80)
	float pitch = 22.0f;		// yukarıdan bakış açısı (derece)
	CATALYST_TOOLTIP("Fareyle döndürme hassasiyeti (derece/piksel)")
	float mouseSensitivity = 0.25f;
	CATALYST_TOOLTIP("Çubukla döndürme hızı (derece/saniye)")
	float stickSpeed = 150.0f;
	CATALYST_TOOLTIP("Ne kadar çabuk yetiştiği")
	float sharpness = 10.0f;
	float sprintFieldOfView = 68.0f;
	// Menüde: adanın merkezi etrafında
	Vector3 orbitCenter{ 0.0f, 1.0f, 0.0f };
	float orbitRadius = 36.0f;
	float orbitHeight = 15.0f;
	float orbitSpeed = 4.0f;	// derece/saniye

	// Menü modu: kamera adanın etrafında döner.
	void setMenuMode(bool menu) {
		m_menu = menu;
		if (!menu)
			m_snap = true;
	}
	// İzleme açısı (oyun başında oyuncunun arkasına).
	void setYaw(float degrees) { m_yaw = degrees; }

	void onStart() override {
		if (const Camera* camera = getComponent<Camera>())
			m_baseFieldOfView = camera->fieldOfView;
	}

	void onUpdate(Timestep ts) override {
		if (m_menu) {
			m_orbitAngle += orbitSpeed * ts;
			const float angle = m_orbitAngle * Mathf::Deg2Rad;
			const Vector3 position = orbitCenter + Vector3(Mathf::sin(angle) * orbitRadius, orbitHeight, Mathf::cos(angle) * orbitRadius);
			getTransform().position = Vector3::lerp(getTransform().position, position, 1.0f - Mathf::exp(-3.0f * ts));
			getTransform().lookAt(orbitCenter);
			return;
		}
		if (!target || ts <= 0.0f)
			return;	// duraklatılmış: kamera da durur

		// Döndürme
		if (Input::isMouseButtonHeld(Mouse::ButtonRight)) {
			const Vector2 mouse = Input::getMouseMovement();
			m_yaw -= mouse.x * mouseSensitivity;
			pitch = Mathf::clamp(pitch + mouse.y * mouseSensitivity, -10.0f, 70.0f);
		}
		const Vector2 look = Input::getActionVector("Look");
		m_yaw -= look.x * stickSpeed * ts;
		pitch = Mathf::clamp(pitch - look.y * stickSpeed * 0.6f * ts, -10.0f, 70.0f);
		distance = Mathf::clamp(distance - Input::getMouseScroll().y * 0.6f, 3.0f, 14.0f);

		// İstenen yer: oyuncunun omzunun arkası
		const Vector3 pivot = target.getTransform().position + Vector3(0.0f, 1.1f, 0.0f);
		const float yaw = m_yaw * Mathf::Deg2Rad, tilt = pitch * Mathf::Deg2Rad;
		const Vector3 back(Mathf::sin(yaw) * Mathf::cos(tilt), Mathf::sin(tilt), Mathf::cos(yaw) * Mathf::cos(tilt));
		float wanted = distance;
		RaycastHit hit;
		if (Physics::raycast(pivot, back, hit, distance, LayerMask::defaultRaycast() & ~LayerMask::get("Oyuncu", "Toplanabilir")))
			wanted = Mathf::max(hit.distance - 0.35f, 0.8f);
		const Vector3 desired = pivot + back * wanted;
		if (m_snap) {
			getTransform().position = desired;
			m_snap = false;
		}
		else {
			getTransform().position = Vector3::lerp(getTransform().position, desired, 1.0f - Mathf::exp(-sharpness * ts));
		}
		getTransform().lookAt(pivot);

		// Koşarken görüş açısı biraz genişler (hız hissi).
		if (Camera* camera = getComponent<Camera>()) {
			const PlayerController* player = target.getComponent<PlayerController>();
			const float wantedFov = player && player->isRunning() ? sprintFieldOfView : m_baseFieldOfView;
			camera->fieldOfView = Mathf::lerp(camera->fieldOfView, wantedFov, 1.0f - Mathf::exp(-5.0f * ts));
		}
	}

private:
	bool m_menu = true;
	bool m_snap = false;
	float m_yaw = 0.0f;
	float m_orbitAngle = 0.0f;
	float m_baseFieldOfView = 60.0f;
};
