#pragma once
#include <Catalyst/Script.h>
#include <functional>
#include <utility>
using namespace Catalyst;

// Ekranı karartıp açan siyah perde (ekranı kaplayan bir UIImage). Sahne geçişlerinde: ekran kararır, o anda iş yapılır
// (oyuncu yerine konur, menü kapanır...), sonra ekran açılır. Oyun duraklatılmışken de çalışır.
class ScreenFader : public Behaviour {
public:
	CATALYST_MIN(0.01)
	float duration = 0.35f;

	// Ekran kararır, then çağrılır, ekran açılır.
	void fadeThrough(std::function<void()> then) {
		m_then = std::move(then);
		m_phase = Phase::Out;
	}
	bool isBusy() const { return m_phase != Phase::Idle; }

	void onStart() override {
		m_alpha = 1.0f;		// oyun karanlıktan açılır
		m_phase = Phase::In;
		apply();
	}

	void onUpdate(Timestep) override {
		const float step = Time::getUnscaledDeltaTime() / duration;
		if (m_phase == Phase::Out) {
			m_alpha = Mathf::min(m_alpha + step, 1.0f);
			if (m_alpha >= 1.0f) {
				if (m_then) {
					std::function<void()> then = std::move(m_then);
					m_then = nullptr;
					then();
				}
				m_phase = Phase::In;
			}
		}
		else if (m_phase == Phase::In) {
			m_alpha = Mathf::max(m_alpha - step, 0.0f);
			if (m_alpha <= 0.0f)
				m_phase = Phase::Idle;
		}
		apply();
	}

private:
	enum class Phase { Idle, Out, In };

	void apply() {
		if (UIImage* image = getComponent<UIImage>()) {
			image->color.a = Mathf::smoothStep(0.0f, 1.0f, m_alpha);
			image->raycastTarget = m_phase != Phase::Idle;	// geçişte tıklamalar arkaya gitmesin
		}
	}

	Phase m_phase = Phase::Idle;
	float m_alpha = 0.0f;
	std::function<void()> m_then;
};
