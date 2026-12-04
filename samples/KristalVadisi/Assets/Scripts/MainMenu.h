#pragma once
#include <Catalyst/Script.h>
#include <format>
using namespace Catalyst;

// Ana menünün içindeki gezinme: "Nasıl Oynanır?" ve "Ayarlar" sayfaları, ses ayarları, başlığın canlanması.
// "Oyna" butonunu oyun yöneticisi dinler (oyunu o başlatır).
class MainMenu : public Behaviour {
public:
	Entity buttons;			// ana sayfa: Oyna, Nasıl Oynanır?, Ayarlar
	Entity helpPage;
	Entity settingsPage;
	Entity helpButton;
	Entity settingsButton;
	Entity helpBackButton;
	Entity settingsBackButton;
	Entity musicDown;
	Entity musicUp;
	Entity effectsDown;
	Entity effectsUp;
	Entity musicBar;		// UIImage: doluluğu ses seviyesi
	Entity effectsBar;
	Entity musicValue;		// "%70"
	Entity effectsValue;
	Entity title;			// hafifçe nefes alır
	Entity titleCrystal;	// süzülür ve sallanır
	// Sayfa değişince yeni sayfa yandan kayarak gelir.
	AnimationCurve slide = AnimationCurve::easeOut(0.0f, 1.0f, 0.35f, 0.0f);

	// Menü açılınca ana sayfa.
	void showMain() { show(buttons); }

	void onStart() override {
		m_pageX = buttons ? buttons.getComponent<RectTransform>()->position.x : 0.0f;
		refreshVolumes();
		show(buttons);
	}

	void onUpdate(Timestep) override {
		const float dt = Time::getUnscaledDeltaTime();
		m_time += dt;
		m_pageTime += dt;

		if (clicked(helpButton))
			show(helpPage);
		if (clicked(settingsButton))
			show(settingsPage);
		// Geri: buton, ya da alt sayfadayken Pause (Escape / Start)
		if (clicked(helpBackButton) || clicked(settingsBackButton) || (m_page != buttons && Input::isActionDown("Pause")))
			show(buttons);
		if (clicked(musicDown))
			changeVolume(AudioGroup::Music, -0.1f);
		if (clicked(musicUp))
			changeVolume(AudioGroup::Music, 0.1f);
		if (clicked(effectsDown))
			changeVolume(AudioGroup::Effects, -0.1f);
		if (clicked(effectsUp))
			changeVolume(AudioGroup::Effects, 0.1f);

		// Açılan sayfa soldan kayarak gelir.
		if (RectTransform* rect = m_page ? m_page.getComponent<RectTransform>() : nullptr)
			rect->position.x = m_pageX - 90.0f * slide.evaluate(m_pageTime);
		// Başlık nefes alır, kristal süzülür.
		if (RectTransform* rect = title ? title.getComponent<RectTransform>() : nullptr) {
			const float breathe = 1.0f + 0.015f * Mathf::sin(m_time * 1.8f);
			rect->scale = Vector2(breathe, breathe);
		}
		if (RectTransform* rect = titleCrystal ? titleCrystal.getComponent<RectTransform>() : nullptr) {
			rect->rotation = 8.0f * Mathf::sin(m_time * 1.3f);
			rect->position.y = m_crystalY + 10.0f * Mathf::sin(m_time * 2.1f);
		}
	}

private:
	static bool clicked(Entity button) {
		const UIButton* component = button ? button.getComponent<UIButton>() : nullptr;
		return component && component->wasClicked();
	}

	void show(Entity page) {
		for (Entity each : { buttons, helpPage, settingsPage })
			if (each)
				each.setActive(each == page);
		m_page = page;
		m_pageTime = 0.0f;
		if (titleCrystal && m_crystalY == 0.0f)
			m_crystalY = titleCrystal.getComponent<RectTransform>()->position.y;
	}

	void changeVolume(AudioGroup group, float delta) {
		const float volume = Mathf::clamp01(Mathf::round((Audio::getVolume(group) + delta) * 10.0f) / 10.0f);
		Audio::setVolume(group, volume);
		refreshVolumes();
	}

	void refreshVolumes() {
		showVolume(musicBar, musicValue, Audio::getVolume(AudioGroup::Music));
		showVolume(effectsBar, effectsValue, Audio::getVolume(AudioGroup::Effects));
	}

	static void showVolume(Entity bar, Entity label, float volume) {
		if (UIImage* image = bar ? bar.getComponent<UIImage>() : nullptr)
			image->fillAmount = volume;
		if (UIText* text = label ? label.getComponent<UIText>() : nullptr)
			text->text = std::format("%{}", static_cast<int>(Mathf::round(volume * 100.0f)));
	}

	Entity m_page;
	float m_pageX = 0.0f;
	float m_pageTime = 10.0f;
	float m_time = 0.0f;
	float m_crystalY = 0.0f;
};
