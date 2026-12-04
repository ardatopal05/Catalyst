#pragma once
#include <Catalyst/Script.h>
#include <format>
#include <string>
#include <vector>
using namespace Catalyst;

// Oyun sırasında ekrandaki göstergeler: kristal sayısı, kalan süre, canlar, ortada büyük duyuru yazısı ve altta ipucu
// kutusu. Oyun yöneticisi değerleri verir; bu script yalnızca gösterir ve canlandırır. Duraklatılınca da canlanabilsin
// diye animasyonlar ölçeksiz süreyle (Time::getUnscaledDeltaTime) ilerler.
class Hud : public Behaviour {
public:
	Entity crystalPanel;
	Entity crystalText;
	Entity crystalIcon;
	Entity timerPanel;
	Entity timerText;
	std::vector<Entity> hearts;
	Texture heartFull;
	Texture heartEmpty;
	Entity banner;		// ortadaki büyük yazı ("BAŞLA!")
	Entity toast;		// alttaki ipucu kutusu (çocuğu "Yazı")
	Color timerColor{ 1.0f, 1.0f, 1.0f, 1.0f };
	Color warningColor{ 1.0f, 0.42f, 0.32f, 1.0f };
	// Bir değer değişince öğenin kısa bir "zıplaması": büyür, geri oturur.
	AnimationCurve pop{ { 0.0f, 1.0f }, { 0.12f, 1.28f }, { 0.32f, 1.0f } };

	void setCrystals(int collected, int total) {
		if (collected > m_crystals)
			m_crystalPop = 0.0f;
		m_crystals = collected;
		setText(crystalText, std::format("{} / {}", collected, total));
	}

	void setTime(float seconds) {
		const int whole = static_cast<int>(Mathf::ceil(Mathf::max(seconds, 0.0f)));
		setText(timerText, std::format("{}:{:02}", whole / 60, whole % 60));
		const bool warning = whole <= 30;
		if (UIText* text = timerText ? timerText.getComponent<UIText>() : nullptr)
			text->color = warning ? warningColor : timerColor;
		if (warning && whole != m_lastSecond)
			m_timerPop = 0.0f;	// son yarım dakikada her saniye atar
		m_lastSecond = whole;
	}

	void setHearts(int count) {
		for (size_t i = 0; i < hearts.size(); ++i) {
			if (UIImage* image = hearts[i] ? hearts[i].getComponent<UIImage>() : nullptr)
				image->texture = static_cast<int>(i) < count ? heartFull : heartEmpty;
		}
		if (count < m_hearts && count >= 0 && static_cast<size_t>(count) < hearts.size()) {
			m_lostHeart = count;
			m_heartPop = 0.0f;
		}
		m_hearts = count;
	}

	void showBanner(const std::string& text, Color color, float seconds = 1.6f) {
		setText(banner, text);
		m_bannerColor = color;
		m_bannerTime = 0.0f;
		m_bannerLength = seconds;
		if (banner)
			banner.setActive(true);
	}

	void showToast(const std::string& text, float seconds = 4.0f) {
		if (!toast)
			return;
		setText(toast.findChild("Yazı"), text);
		toast.setActive(true);
		m_toastTime = 0.0f;
		m_toastLength = seconds;
	}

	// Yeni oyun: animasyonlar sıfırdan.
	void reset(int total, int maxHearts, float seconds) {
		m_crystals = 0;
		m_hearts = maxHearts;
		m_lastSecond = -1;
		setCrystals(0, total);
		setHearts(maxHearts);
		setTime(seconds);
		m_crystalPop = m_timerPop = m_heartPop = 1.0f;
		if (banner)
			banner.setActive(false);
		if (toast)
			toast.setActive(false);
	}

	void onUpdate(Timestep) override {
		const float dt = Time::getUnscaledDeltaTime();
		m_crystalPop += dt;
		m_timerPop += dt;
		m_heartPop += dt;
		setScale(crystalIcon, pop.evaluate(m_crystalPop) * 1.0f);
		setScale(crystalPanel, 1.0f + (pop.evaluate(m_crystalPop) - 1.0f) * 0.25f);
		setScale(timerPanel, 1.0f + (pop.evaluate(m_timerPop) - 1.0f) * 0.35f);
		if (m_lostHeart >= 0 && static_cast<size_t>(m_lostHeart) < hearts.size())
			setScale(hearts[m_lostHeart], pop.evaluate(m_heartPop));

		// Duyuru: büyüyerek gelir, bekler, solarak gider.
		if (banner && banner.isActive()) {
			m_bannerTime += dt;
			const float appear = Mathf::clamp01(m_bannerTime / 0.25f);
			const float fade = 1.0f - Mathf::clamp01((m_bannerTime - (m_bannerLength - 0.4f)) / 0.4f);
			setScale(banner, Mathf::lerp(1.6f, 1.0f, Mathf::smoothStep(0.0f, 1.0f, appear)));
			if (UIText* text = banner.getComponent<UIText>()) {
				text->color = Color(m_bannerColor.r, m_bannerColor.g, m_bannerColor.b, appear * fade);
				text->outlineColor.a = appear * fade;
			}
			if (m_bannerTime >= m_bannerLength)
				banner.setActive(false);
		}
		// İpucu: aşağıdan kayarak gelir, süresi bitince solar.
		if (toast && toast.isActive()) {
			m_toastTime += dt;
			const float appear = Mathf::smoothStep(0.0f, 1.0f, Mathf::clamp01(m_toastTime / 0.3f));
			const float alpha = appear * (1.0f - Mathf::clamp01((m_toastTime - m_toastLength) / 0.4f));
			if (RectTransform* rect = toast.getComponent<RectTransform>())
				rect->position.y = Mathf::lerp(40.0f, -48.0f, appear);
			if (UIImage* image = toast.getComponent<UIImage>())
				image->color.a = 0.82f * alpha;
			if (Entity label = toast.findChild("Yazı"))
				if (UIText* text = label.getComponent<UIText>())
					text->color.a = alpha;
			if (m_toastTime > m_toastLength + 0.4f)
				toast.setActive(false);
		}
	}

private:
	static void setText(Entity entity, const std::string& value) {
		if (UIText* text = entity ? entity.getComponent<UIText>() : nullptr)
			text->text = value;
	}
	static void setScale(Entity entity, float scale) {
		if (RectTransform* rect = entity ? entity.getComponent<RectTransform>() : nullptr)
			rect->scale = Vector2(scale, scale);
	}

	int m_crystals = 0;
	int m_hearts = 3;
	int m_lostHeart = -1;
	int m_lastSecond = -1;
	float m_crystalPop = 1.0f;
	float m_timerPop = 1.0f;
	float m_heartPop = 1.0f;
	Color m_bannerColor = Color::white;
	float m_bannerTime = 0.0f;
	float m_bannerLength = 1.6f;
	float m_toastTime = 0.0f;
	float m_toastLength = 4.0f;
};
