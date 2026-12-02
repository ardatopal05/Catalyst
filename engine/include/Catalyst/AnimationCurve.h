#pragma once
#include "Catalyst/Export.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace Catalyst {
	// Bir anahtarın iki yanındaki eğimin nasıl belirlendiği.
	enum class CurveTangentMode : uint8_t {
		Smooth,		// komşu anahtarlara göre yumuşak; tepe ve çukurlarda düz (değer taşmaz)
		Linear,		// komşu anahtarlara düz çizgi
		Constant,	// basamak: bu anahtarın iki yanındaki aralıkta değer bir önceki anahtarda kalır, anahtarda atlar
		Free,		// eğimler elle (inTangent, outTangent)
	};

	// Eğri anahtarlarının dışındaki zamanlarda ne olur.
	enum class CurveWrapMode : uint8_t {
		Clamp,		// uçtaki değerde kalır
		Loop,		// baştan tekrar eder
		PingPong,	// ileri geri gider
	};

	// Eğrinin bir noktası. Eğimler değer/saniye.
	struct Keyframe {
		float time = 0.0f;
		float value = 0.0f;
		float inTangent = 0.0f;		// anahtara gelirken
		float outTangent = 0.0f;	// anahtardan çıkarken
		CurveTangentMode mode = CurveTangentMode::Smooth;

		bool operator==(const Keyframe&) const = default;
	};

	// Zamana bağlı bir değer (Unity'deki AnimationCurve): zıplamanın yüksekliği, kapının açılışı, bir şeyin yumuşakça
	// büyüyüp küçülmesi... Script'in public alanı olarak yazılırsa Inspector'da eğri düzenleyicisiyle çizilir ve sahneyle
	// kaydedilir.
	//
	//   AnimationCurve bob = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 0.25f);   // 1 saniyede 0'dan 0.25'e yumuşakça
	//   ...
	//   bob.wrapMode = CurveWrapMode::PingPong;
	//   getTransform().position.y = baseHeight + bob.evaluate(Time::getElapsedTime());
	class CATALYST_API AnimationCurve {
	public:
		CurveWrapMode wrapMode = CurveWrapMode::Clamp;

		AnimationCurve() = default;
		AnimationCurve(std::initializer_list<Keyframe> keys);

		// time anındaki değer (anahtar yoksa 0).
		float evaluate(float time) const;
		// Time::getElapsedTime() gibi double zamanlar ve tamsayılar için.
		float evaluate(double time) const { return evaluate(static_cast<float>(time)); }
		float evaluate(int time) const { return evaluate(static_cast<float>(time)); }

		// Zamanına göre sıralı yere anahtar ekler ve sırasını döner; aynı zamanda anahtar varsa onun değeri değişir.
		size_t addKey(float time, float value, CurveTangentMode mode = CurveTangentMode::Smooth);
		size_t addKey(const Keyframe& key);
		void removeKey(size_t index);
		// Anahtarı değiştirir (zamanı komşularını geçerse sırası değişir) ve yeni sırasını döner.
		size_t setKey(size_t index, const Keyframe& key);
		void setKeys(std::vector<Keyframe> keys);
		void clear();

		size_t getKeyCount() const { return m_keys.size(); }
		const Keyframe& getKey(size_t index) const { return m_keys[index]; }
		const std::vector<Keyframe>& getKeys() const { return m_keys; }
		float getStartTime() const;
		float getEndTime() const;
		float getLength() const { return getEndTime() - getStartTime(); }

		// Hazır eğriler.
		static AnimationCurve constant(float startTime, float endTime, float value);
		static AnimationCurve linear(float startTime, float startValue, float endTime, float endValue);
		static AnimationCurve easeInOut(float startTime, float startValue, float endTime, float endValue);	// yavaş başlar, yavaş biter
		static AnimationCurve easeIn(float startTime, float startValue, float endTime, float endValue);		// yavaş başlar, hızlanarak biter
		static AnimationCurve easeOut(float startTime, float startValue, float endTime, float endValue);	// hızlı başlar, yavaşlayarak biter

		bool operator==(const AnimationCurve&) const = default;
	private:
		// Smooth ve Linear anahtarların eğimleri komşularından (anahtarlar değişince kendiliğinden).
		void updateTangents();

		std::vector<Keyframe> m_keys;	// zamana göre sıralı
	};
}
