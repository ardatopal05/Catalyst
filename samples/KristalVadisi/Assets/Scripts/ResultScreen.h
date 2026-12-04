#pragma once
#include <Catalyst/Script.h>
#include <format>
#include <string>
#include <vector>
using namespace Catalyst;

// Bir oyunun sonucu (oyun yöneticisi doldurur).
struct GameResult {
	bool won = false;
	int crystals = 0;
	int totalCrystals = 0;
	float timeLeft = 0.0f;
	int hearts = 0;
	int maxHearts = 0;
	int score = 0;
	int stars = 0;
};

// Oyunun sonu: başlık, kazanılan yıldızlar (birer birer belirir), istatistikler ve sayarak yükselen puan.
// Butonlarını (Tekrar Oyna, Ana Menü) oyun yöneticisi dinler.
class ResultScreen : public Behaviour {
public:
	Entity title;
	Entity subtitle;
	std::vector<Entity> stars;
	Texture starFull;
	Texture starEmpty;
	Entity rays;			// yıldızların arkasında dönen ışınlar
	Entity crystalsValue;
	Entity timeValue;
	Entity heartsValue;
	Entity scoreValue;
	AudioClip starSound;
	Entity uiAudio;
	AnimationCurve starPop{ { 0.0f, 0.0f }, { 0.16f, 1.3f }, { 0.3f, 1.0f } };
	CATALYST_MIN(0.1)
	float starInterval = 0.45f;

	void show(const std::string& heading, const std::string& message, const GameResult& result) {
		getEntity().setActive(true);
		setText(title, heading);
		setText(subtitle, message);
		setText(crystalsValue, std::format("{} / {}", result.crystals, result.totalCrystals));
		const int seconds = static_cast<int>(Mathf::ceil(result.timeLeft));
		setText(timeValue, std::format("{}:{:02}", seconds / 60, seconds % 60));
		setText(heartsValue, std::format("{} / {}", result.hearts, result.maxHearts));
		setText(scoreValue, "0");
		if (UIText* text = title ? title.getComponent<UIText>() : nullptr)
			text->color = result.won ? Color(1.0f, 0.86f, 0.32f) : Color(1.0f, 0.5f, 0.42f);
		for (Entity star : stars) {
			if (UIImage* image = star.getComponent<UIImage>())
				image->texture = starEmpty;
			star.getComponent<RectTransform>()->scale = Vector2::one;
		}
		if (rays)
			rays.setActive(result.won);
		m_result = result;
		m_time = 0.0f;
		m_shownStars = 0;
	}

	void onUpdate(Timestep) override {
		const float dt = Time::getUnscaledDeltaTime();
		m_time += dt;
		// Yıldızlar: kart açıldıktan sonra sırayla
		const float first = 0.5f;
		for (int i = 0; i < m_result.stars && i < static_cast<int>(stars.size()); ++i) {
			const float t = m_time - first - starInterval * static_cast<float>(i);
			if (t < 0.0f)
				break;
			if (i >= m_shownStars) {
				m_shownStars = i + 1;
				if (UIImage* image = stars[i].getComponent<UIImage>())
					image->texture = starFull;
				if (AudioSource* source = uiAudio ? uiAudio.getComponent<AudioSource>() : nullptr)
					source->playOneShot(starSound, 0.9f);
			}
			const float scale = starPop.evaluate(t);
			stars[i].getComponent<RectTransform>()->scale = Vector2(scale, scale);
		}
		// Puan sayarak yükselir.
		const float counting = Mathf::clamp01((m_time - 0.4f) / 1.2f);
		const int shown = static_cast<int>(Mathf::round(static_cast<float>(m_result.score) * Mathf::smoothStep(0.0f, 1.0f, counting)));
		setText(scoreValue, std::format("{}", shown));
		if (RectTransform* rect = rays ? rays.getComponent<RectTransform>() : nullptr)
			rect->rotation = m_time * 18.0f;
	}

private:
	static void setText(Entity entity, const std::string& value) {
		if (UIText* text = entity ? entity.getComponent<UIText>() : nullptr)
			text->text = value;
	}

	GameResult m_result;
	float m_time = 0.0f;
	int m_shownStars = 0;
};
