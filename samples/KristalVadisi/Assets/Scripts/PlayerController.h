#pragma once
#include <Catalyst/Script.h>
#include "MovingPlatform.h"
using namespace Catalyst;

// Oyuncunun karakteri. Move ile kameranın baktığı yöne göre yürür, Sprint basılıyken koşar, Jump ile zıplar.
// Gövde fizikle hareket eder (RigidBody + CapsuleCollider, dönüşleri kilitli); model (çocuk nesne) gittiği yöne döner
// ve hızına göre animasyon oynatır (Animator klipleri: Survey, Walk, Run).
class PlayerController : public Behaviour {
public:
	CATALYST_MIN(0)
	float walkSpeed = 4.5f;
	CATALYST_MIN(0)
	float runSpeed = 7.5f;
	CATALYST_MIN(0)
	CATALYST_TOOLTIP("Zıplamanın yüksekliği (metre)")
	float jumpHeight = 1.7f;
	CATALYST_MIN(0)
	float acceleration = 45.0f;
	CATALYST_MIN(0)
	CATALYST_TOOLTIP("Havadayken yön değiştirme hızı")
	float airAcceleration = 22.0f;
	CATALYST_RANGE(0, 1440)
	CATALYST_TOOLTIP("Modelin dönme hızı (derece/saniye)")
	float turnSpeed = 720.0f;
	Entity model;		// karakterin modeli: döndürülür, animasyonu oynatılır
	Entity cameraRig;	// yürüme yönü bu kameraya göre
	Entity shadow;		// ayaklarının altındaki yuvarlak gölge
	AudioClip jumpSound;
	AudioClip landSound;
	CATALYST_NON_SERIALIZED
	bool controlsEnabled = false;

	bool isGrounded() const { return m_grounded; }
	// Yerdeki yatay hızı (m/sn; üstünde durduğu platformun hızı hariç).
	float getSpeed() const { return m_speed; }
	bool isRunning() const { return m_sprint && m_speed > walkSpeed + 0.5f; }
	bool isInvulnerable() const { return m_invulnerable > 0.0f; }

	// Verilen yere ışınlar; yüzü yawDegrees yönüne döner (0: +Z, 180: -Z).
	void teleport(const Vector3& position, float yawDegrees) {
		getTransform().position = position;
		if (RigidBody* body = getComponent<RigidBody>())
			body->setVelocity(Vector3::zero);
		m_yaw = m_targetYaw = yawDegrees;
		m_jumpBuffer = m_knockback = m_bounce = 0.0f;
		m_platformVelocity = Vector3::zero;
		if (model)
			model.getTransform().rotation = Quaternion::euler(0.0f, m_yaw, 0.0f);
	}

	// Bir şeye çarpınca geri savrulur: kısa bir süre kontrol edilemez, bir süre de hasar almaz.
	void knockback(const Vector3& from) {
		Vector3 away = getTransform().position - from;
		away.y = 0.0f;
		away = away.length() > 0.01f ? away.normalized() : -model.getTransform().forward();
		if (RigidBody* body = getComponent<RigidBody>())
			body->setVelocity(away * 7.0f + Vector3::up * 6.0f);
		m_knockback = 0.45f;
		m_invulnerable = 1.6f;
	}

	// Zıplatan nesneler (mantar) çağırır: bir sonraki fizik adımında yukarı fırlar.
	void bounce(float upwardSpeed) { m_bounce = upwardSpeed; }

	void onUpdate(Timestep ts) override {
		// Girdi her frame okunur (fizik adımı bir frame'de birkaç kez ya da hiç çalışmayabilir).
		if (controlsEnabled) {
			m_move = Input::getActionVector("Move");
			m_sprint = Input::isActionHeld("Sprint");
			if (Input::isActionDown("Jump"))
				m_jumpBuffer = 0.15f;	// yere değmeden az önce basılan zıplama da sayılır
		}
		else {
			m_move = Vector2::zero;
			m_sprint = false;
			m_jumpBuffer = 0.0f;
		}
		m_jumpBuffer = Mathf::max(m_jumpBuffer - ts, 0.0f);
		m_invulnerable = Mathf::max(m_invulnerable - ts, 0.0f);
		updateModel(ts);
		updateShadow();
	}

	void onFixedUpdate(Timestep ts) override {
		RigidBody* body = getComponent<RigidBody>();
		if (!body)
			return;
		const Vector3 position = getTransform().position;
		Vector3 velocity = body->getVelocity();

		// Yerde mi: ayakların altına küçük bir küre atılır (oyuncunun ve toplanabilirlerin katmanı hariç).
		RaycastHit hit;
		Vector3 platformVelocity;
		m_grounded = false;
		if (velocity.y < 4.0f && Physics::sphereCast(position + Vector3(0.0f, 0.45f, 0.0f), 0.3f, Vector3::down, hit, 0.3f, groundLayers())
			&& hit.normal.y > 0.6f) {
			m_grounded = true;
			if (MovingPlatform* platform = hit.entity.getComponent<MovingPlatform>())
				platformVelocity = platform->getVelocity();
		}
		if (m_grounded && !m_wasGrounded && m_fallSpeed < -6.0f)
			Audio::playClipAtPoint(landSound, position, 0.7f);
		m_wasGrounded = m_grounded;
		m_fallSpeed = velocity.y;
		m_coyote = m_grounded ? 0.12f : Mathf::max(m_coyote - ts, 0.0f);	// kenardan düşerken kısa bir süre zıplanabilir

		if (m_knockback > 0.0f) {
			m_knockback -= ts;
			return;
		}

		// Kameraya göre yön: ileri kameranın baktığı yer (yatayda).
		Vector3 forward = Vector3::forward;
		if (cameraRig) {
			forward = cameraRig.getTransform().forward();
			forward.y = 0.0f;
			forward = forward.length() > 0.01f ? forward.normalized() : Vector3::forward;
		}
		const Vector3 right = Vector3::cross(forward, Vector3::up);
		Vector3 wish = right * m_move.x + forward * m_move.y;
		if (wish.length() > 1.0f)
			wish = wish.normalized();
		if (wish.length() > 0.1f)
			m_targetYaw = Mathf::atan2(wish.x, wish.z) * Mathf::Rad2Deg;

		Vector3 horizontal(velocity.x - m_platformVelocity.x, 0.0f, velocity.z - m_platformVelocity.z);
		horizontal = Vector3::moveTowards(horizontal, wish * (m_sprint ? runSpeed : walkSpeed),
			(m_grounded ? acceleration : airAcceleration) * ts);
		m_speed = horizontal.length();

		if (m_bounce > 0.0f) {
			velocity.y = m_bounce;
			m_bounce = 0.0f;
			m_coyote = 0.0f;
			m_grounded = false;
		}
		else if (m_jumpBuffer > 0.0f && m_coyote > 0.0f) {
			velocity.y = Mathf::sqrt(2.0f * Mathf::abs(Physics::getGravity().y) * jumpHeight);
			m_jumpBuffer = 0.0f;
			m_coyote = 0.0f;
			m_grounded = false;
			Audio::playClipAtPoint(jumpSound, position, 0.6f);
		}
		// Platformun hızı yalnızca üstündeyken eklenir (zıplayınca bırakılır).
		m_platformVelocity = m_grounded ? platformVelocity : Vector3::zero;
		body->setVelocity(horizontal + m_platformVelocity + Vector3(0.0f, velocity.y, 0.0f));
	}

private:
	static LayerMask groundLayers() { return LayerMask::defaultRaycast() & ~LayerMask::get("Oyuncu", "Toplanabilir"); }

	void updateModel(float ts) {
		if (!model)
			return;
		m_yaw += Mathf::clamp(Mathf::deltaAngle(m_yaw, m_targetYaw), -turnSpeed * ts, turnSpeed * ts);
		model.getTransform().rotation = Quaternion::euler(0.0f, m_yaw, 0.0f);
		// Hasar aldıktan sonra yanıp söner.
		model.setActive(m_invulnerable <= 0.0f || Mathf::repeat(m_invulnerable, 0.2f) > 0.07f);

		Animator* animator = model.getComponent<Animator>();
		if (!animator)
			return;
		const char* clip = "Survey";
		float speed = 1.0f;
		if (!m_grounded) {
			clip = "Run";
			speed = 0.5f;
		}
		else if (m_speed > walkSpeed + 0.8f) {
			clip = "Run";
			speed = Mathf::clamp(m_speed / runSpeed, 0.6f, 1.3f);
		}
		else if (m_speed > 0.4f) {
			clip = "Walk";
			speed = Mathf::clamp(m_speed / walkSpeed * 1.3f, 0.5f, 1.6f);
		}
		if (!animator->isPlaying(clip))
			animator->play(clip, 0.2f);
		animator->speed = speed;
	}

	// Gölge: aşağıya ışın atılır, çarptığı yere yüzeye yatık konur; yükseldikçe küçülür.
	void updateShadow() {
		if (!shadow)
			return;
		RaycastHit hit;
		const Vector3 origin = getTransform().position + Vector3(0.0f, 0.3f, 0.0f);
		const bool found = Physics::raycast(origin, Vector3::down, hit, 30.0f, groundLayers());
		shadow.setActive(found);
		if (!found)
			return;
		Transform& transform = shadow.getTransform();
		transform.setWorldPosition(hit.point + hit.normal * 0.03f);
		transform.setWorldRotation(Quaternion::fromToRotation(Vector3::up, hit.normal));
		const float size = Mathf::lerp(1.0f, 0.45f, (hit.distance - 0.3f) / 6.0f);
		transform.scale = Vector3(size, 1.0f, size);
	}

	Vector2 m_move;
	bool m_sprint = false;
	bool m_grounded = false;
	bool m_wasGrounded = false;
	float m_fallSpeed = 0.0f;
	float m_coyote = 0.0f;
	float m_jumpBuffer = 0.0f;
	float m_knockback = 0.0f;
	float m_invulnerable = 0.0f;
	float m_bounce = 0.0f;
	float m_speed = 0.0f;
	float m_yaw = 180.0f;
	float m_targetYaw = 180.0f;
	Vector3 m_platformVelocity;
};
