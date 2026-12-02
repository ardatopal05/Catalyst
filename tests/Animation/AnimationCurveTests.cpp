#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Serialization/SceneSerializer.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace Catalyst;

// AnimationCurve (roadmap 9.5): değerlendirme, eğim modları, uçlar, anahtar işlemleri, script alanı olarak kaydetme.

namespace CurveTestTypes {
	class Bouncer : public Behaviour {
	public:
		AnimationCurve height = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 2.0f);
		std::vector<AnimationCurve> extra;
	};
}

using namespace CurveTestTypes;

namespace {
	float smoothstep(float s) {
		return s * s * (3.0f - 2.0f * s);
	}
}

TEST_SUITE("AnimationCurve") {
	TEST_CASE("hazır eğriler: doğrusal, yumuşak, hızlanan, yavaşlayan, sabit; boş ve tek anahtarlı eğri") {
		CHECK(AnimationCurve().evaluate(3.0f) == 0.0f);
		AnimationCurve single;
		single.addKey(1.0f, 7.0f);
		CHECK(single.evaluate(-5.0f) == 7.0f);
		CHECK(single.evaluate(5.0f) == 7.0f);

		const AnimationCurve linear = AnimationCurve::linear(0.0f, 0.0f, 2.0f, 4.0f);
		CHECK(linear.evaluate(0.5f) == doctest::Approx(1.0f));
		CHECK(linear.evaluate(0.5) == doctest::Approx(1.0f));	// double (Time::getElapsedTime)
		CHECK(linear.evaluate(1) == doctest::Approx(2.0f));		// tamsayı
		CHECK(linear.evaluate(1.5f) == doctest::Approx(3.0f));
		CHECK(linear.getLength() == 2.0f);

		const AnimationCurve smooth = AnimationCurve::easeInOut(0.0f, 0.0f, 1.0f, 1.0f);
		CHECK(smooth.evaluate(0.25f) == doctest::Approx(smoothstep(0.25f)));
		CHECK(smooth.evaluate(0.5f) == doctest::Approx(0.5f));

		const AnimationCurve easeIn = AnimationCurve::easeIn(0.0f, 0.0f, 1.0f, 1.0f);
		const AnimationCurve easeOut = AnimationCurve::easeOut(0.0f, 0.0f, 1.0f, 1.0f);
		CHECK(easeIn.evaluate(0.5f) < 0.5f);
		CHECK(easeOut.evaluate(0.5f) > 0.5f);
		CHECK(easeIn.evaluate(0.1f) < 0.05f);	// yavaş başlar
		CHECK(easeIn.evaluate(1.0f) == doctest::Approx(1.0f));
		CHECK(easeOut.evaluate(0.1f) > 0.15f);	// hızlı başlar

		const AnimationCurve flat = AnimationCurve::constant(0.0f, 3.0f, 2.5f);
		CHECK(flat.evaluate(1.7f) == doctest::Approx(2.5f));
	}

	TEST_CASE("eğim modları: Smooth tepe ve çukurda taşmaz; Constant basamak; Free elle verilen eğim") {
		AnimationCurve peak;
		peak.addKey(0.0f, 0.0f);
		peak.addKey(1.0f, 1.0f);
		peak.addKey(2.0f, 0.0f);
		float highest = -1.0f;
		for (int i = 0; i <= 200; ++i)
			highest = std::max(highest, peak.evaluate(static_cast<float>(i) / 100.0f));
		CHECK(highest == doctest::Approx(1.0f));
		CHECK(peak.getKey(1).outTangent == 0.0f);

		// Tekdüze artan ortadaki anahtar: komşuların arasındaki eğim.
		AnimationCurve rising;
		rising.addKey(0.0f, 0.0f);
		rising.addKey(1.0f, 1.0f);
		rising.addKey(2.0f, 4.0f);
		CHECK(rising.getKey(1).inTangent == doctest::Approx(2.0f));

		// Sona çok yakın değerli ortadaki anahtar: eğim sınırlanır, eğri son değeri aşmaz (tekdüze kalır).
		AnimationCurve nearTop;
		nearTop.addKey(0.0f, 0.0f);
		nearTop.addKey(0.4f, 1.9f);
		nearTop.addKey(1.0f, 2.0f);
		float previousValue = -1.0f;
		bool monotonic = true;
		for (int i = 0; i <= 100; ++i) {
			const float value = nearTop.evaluate(static_cast<float>(i) / 100.0f);
			monotonic &= value >= previousValue - 1.0e-5f && value <= 2.0f + 1.0e-5f;
			previousValue = value;
		}
		CHECK(monotonic);

		AnimationCurve steps;
		steps.addKey(0.0f, 1.0f, CurveTangentMode::Constant);
		steps.addKey(1.0f, 5.0f, CurveTangentMode::Constant);
		steps.addKey(2.0f, 3.0f, CurveTangentMode::Constant);
		CHECK(steps.evaluate(0.99f) == 1.0f);
		CHECK(steps.evaluate(1.0f) == 5.0f);
		CHECK(steps.evaluate(1.5f) == 5.0f);
		CHECK(steps.evaluate(2.5f) == 3.0f);

		// Free: düz çizgi eğimiyle verilen iki anahtar doğrusal olur.
		AnimationCurve free;
		free.addKey({ 0.0f, 0.0f, 3.0f, 3.0f, CurveTangentMode::Free });
		free.addKey({ 2.0f, 6.0f, 3.0f, 3.0f, CurveTangentMode::Free });
		CHECK(free.evaluate(0.5f) == doctest::Approx(1.5f));
		CHECK(free.getKey(0).outTangent == 3.0f);

		// Linear modlu anahtar komşusuna düz çizgi çeker; mod değişince eğimler yeniden hesaplanır.
		Keyframe key = rising.getKey(1);
		key.mode = CurveTangentMode::Linear;
		rising.setKey(1, key);
		CHECK(rising.getKey(1).inTangent == doctest::Approx(1.0f));
		CHECK(rising.getKey(1).outTangent == doctest::Approx(3.0f));
	}

	TEST_CASE("uçlar: Clamp uçta kalır, Loop tekrar eder, PingPong ileri geri gider (negatif zamanda da)") {
		AnimationCurve curve = AnimationCurve::linear(1.0f, 0.0f, 3.0f, 2.0f);
		CHECK(curve.evaluate(0.0f) == 0.0f);
		CHECK(curve.evaluate(10.0f) == 2.0f);
		curve.wrapMode = CurveWrapMode::Loop;
		CHECK(curve.evaluate(3.5f) == doctest::Approx(0.5f));
		CHECK(curve.evaluate(0.5f) == doctest::Approx(1.5f));
		CHECK(curve.evaluate(-0.5f) == doctest::Approx(0.5f));
		curve.wrapMode = CurveWrapMode::PingPong;
		CHECK(curve.evaluate(3.5f) == doctest::Approx(1.5f));
		CHECK(curve.evaluate(5.5f) == doctest::Approx(0.5f));
		CHECK(curve.evaluate(0.5f) == doctest::Approx(0.5f));
		CHECK(curve.evaluate(std::numeric_limits<float>::infinity()) == 0.0f);	// sonlu olmayan zaman: ilk anahtar
	}

	TEST_CASE("anahtar işlemleri: sıralı ekleme, aynı zamanda değiştirme, sırası değişen setKey, silme, setKeys") {
		AnimationCurve curve;
		CHECK(curve.addKey(2.0f, 20.0f) == 0);
		CHECK(curve.addKey(0.0f, 0.0f) == 0);
		CHECK(curve.addKey(1.0f, 10.0f) == 1);
		REQUIRE(curve.getKeyCount() == 3);
		CHECK(curve.getKey(2).time == 2.0f);
		CHECK(curve.addKey(1.0f, 15.0f) == 1);	// aynı zaman: yerine
		CHECK(curve.getKeyCount() == 3);
		CHECK(curve.getKey(1).value == 15.0f);

		Keyframe moved = curve.getKey(0);
		moved.time = 5.0f;
		CHECK(curve.setKey(0, moved) == 2);
		CHECK(curve.getKey(0).time == 1.0f);
		CHECK(curve.getStartTime() == 1.0f);
		CHECK(curve.getEndTime() == 5.0f);

		curve.removeKey(1);
		CHECK(curve.getKeyCount() == 2);
		curve.removeKey(10);	// geçersiz sıra: bir şey yapmaz
		CHECK(curve.getKeyCount() == 2);
		CHECK(curve.addKey(std::numeric_limits<float>::quiet_NaN(), 1.0f) == 2);	// sonlu olmayan: eklenmez
		CHECK(curve.getKeyCount() == 2);

		curve.setKeys({ { 3.0f, 1.0f }, { 1.0f, 2.0f }, { 3.0f, 4.0f } });
		REQUIRE(curve.getKeyCount() == 2);
		CHECK(curve.getKey(0).time == 1.0f);
		CHECK(curve.getKey(1).value == 4.0f);	// aynı zamanlılardan sonuncusu
		curve.clear();
		CHECK(curve.getKeyCount() == 0);
	}

	TEST_CASE("script alanı: reflection türü, sahne dosyasında gidip gelir (eğimler, modlar, uçlar, dizi)") {
		Reflection::reflectBehaviour<Bouncer>()
			.field("height", &Bouncer::height)
			.field("extra", &Bouncer::extra);
		const Reflection::TypeInfo* type = Reflection::findType(Catalyst::Detail::behaviourTypeOf<Bouncer>().name);
		REQUIRE(type != nullptr);
		CHECK(type->fields[0].kind == Reflection::FieldKind::Curve);
		CHECK(type->fields[1].kind == Reflection::FieldKind::Array);
		CHECK(type->fields[1].elementKind == Reflection::FieldKind::Curve);

		Scene scene("Eğri");
		const Entity entity = scene.createEntity("Top");
		Bouncer& bouncer = entity.addComponent<Bouncer>();
		bouncer.height.wrapMode = CurveWrapMode::PingPong;
		bouncer.height.addKey({ 0.5f, 3.0f, -1.5f, 2.25f, CurveTangentMode::Free });
		bouncer.height.addKey(0.75f, 1.0f, CurveTangentMode::Constant);
		bouncer.extra = { AnimationCurve::linear(0.0f, 1.0f, 4.0f, 0.0f), AnimationCurve() };

		const std::string text = SceneSerializer::serialize(scene);
		CHECK(text.find("PingPong") != std::string::npos);
		Scene loaded("Yüklenen");
		REQUIRE(SceneSerializer::deserialize(loaded, text));
		const Entity read = loaded.findByName("Top");
		REQUIRE(read);
		const Bouncer* copy = read.getComponent<Bouncer>();
		REQUIRE(copy);
		CHECK(copy->height == bouncer.height);
		CHECK(copy->height.getKey(1).mode == CurveTangentMode::Free);
		CHECK(copy->height.getKey(1).outTangent == 2.25f);
		CHECK(copy->height.evaluate(0.6f) == doctest::Approx(bouncer.height.evaluate(0.6f)));
		REQUIRE(copy->extra.size() == 2);
		CHECK(copy->extra[0] == bouncer.extra[0]);
		CHECK(copy->extra[1].getKeyCount() == 0);
	}
}
