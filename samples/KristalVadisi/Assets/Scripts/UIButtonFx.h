#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

// Butonun canlı görünmesi: üstüne gelince (fare ya da klavye/gamepad ile seçilince) büyür ve rengi açılır, basılınca
// yüzü aşağı iner; ses çalar. Buton iki katmanlı: kendi resmi alttaki koyu "dudak", face çocuğu üstteki renkli yüz.
class UIButtonFx : public Behaviour {
public:
	Entity face;
	Color faceColor{ 1.0f, 0.62f, 0.2f, 1.0f };
	Color faceHoverColor{ 1.0f, 0.74f, 0.34f, 1.0f };
	CATALYST_RANGE(1, 1.3)
	float hoverScale = 1.06f;
	CATALYST_TOOLTIP("Basılıyken yüzün inişi (UI pikseli)")
	float pressDepth = 6.0f;
	AudioClip hoverSound;
	AudioClip clickSound;
	Entity uiAudio;		// arayüz seslerini çalan AudioSource

	void onUpdate(Timestep) override {
		const UIButton* button = getComponent<UIButton>();
		RectTransform* rect = getComponent<RectTransform>();
		if (!button || !rect)
			return;
		const float dt = Time::getUnscaledDeltaTime();
		// Menü yeniden açıldı: önceki halinden değil baştan başla.
		if (Time::getFrameCount() > m_lastFrame + 1) {
			m_scale = 1.0f;
			m_wasHovered = button->isHovered();
		}
		m_lastFrame = Time::getFrameCount();

		const bool hovered = button->interactable && button->isHovered();
		if (hovered && !m_wasHovered)
			play(hoverSound, 0.5f);
		if (button->wasClicked())
			play(clickSound, 0.9f);
		m_wasHovered = hovered;

		const float target = button->isPressed() ? 0.98f : hovered ? hoverScale : 1.0f;
		m_scale = Mathf::lerp(m_scale, target, 1.0f - Mathf::exp(-20.0f * dt));
		rect->scale = Vector2(m_scale, m_scale);
		if (face) {
			if (RectTransform* faceRect = face.getComponent<RectTransform>())
				faceRect->position.y = Mathf::lerp(faceRect->position.y, button->isPressed() ? pressDepth : 0.0f, 1.0f - Mathf::exp(-30.0f * dt));
			if (UIImage* image = face.getComponent<UIImage>())
				image->color = Color::lerp(image->color, hovered ? faceHoverColor : faceColor, 1.0f - Mathf::exp(-20.0f * dt));
		}
	}

private:
	void play(const AudioClip& clip, float volume) {
		if (AudioSource* source = uiAudio ? uiAudio.getComponent<AudioSource>() : nullptr)
			source->playOneShot(clip, volume);
	}

	float m_scale = 1.0f;
	bool m_wasHovered = false;
	uint64_t m_lastFrame = 0;
};
