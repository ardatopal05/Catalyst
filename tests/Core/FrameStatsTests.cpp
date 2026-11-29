#include <doctest/doctest.h>
#include "Core/Time.h"

using namespace Catalyst;

TEST_SUITE("FrameStatsCounter") {
	TEST_CASE("örnekleme aralığı dolmadan istatistik üretilmez") {
		FrameStatsCounter counter(0.5f);
		CHECK_FALSE(counter.addFrame(0.1f));
		CHECK_FALSE(counter.addFrame(0.1f));
		CHECK(counter.getStats().fps == 0.0f);
	}

	TEST_CASE("sabit frame süresinde FPS ve ortalama doğru hesaplanır") {
		FrameStatsCounter counter(0.5f);
		bool updated = false;
		// 0.01 sn'lik frame'ler: 100 FPS, 10 ms. Aralık ~50. frame'de dolar
		// (float toplamı yuvarlamadan dolayı 50 ya da 51; sonuç ikisinde de aynı).
		for (int i = 0; i < 100 && !updated; ++i)
			updated = counter.addFrame(0.01f);

		REQUIRE(updated);
		CHECK(counter.getStats().fps == doctest::Approx(100.0f).epsilon(0.01));
		CHECK(counter.getStats().averageFrameTimeMs == doctest::Approx(10.0f).epsilon(0.01));
		CHECK(counter.getStats().minFrameTimeMs == doctest::Approx(10.0f));
		CHECK(counter.getStats().maxFrameTimeMs == doctest::Approx(10.0f));
	}

	TEST_CASE("max frame süresi takılmayı gösterir, ortalama yumuşatır") {
		FrameStatsCounter counter(0.5f);
		counter.addFrame(0.010f);
		counter.addFrame(0.100f);	// takılma
		counter.addFrame(0.010f);
		const bool updated = counter.addFrame(0.400f);	// toplam 0.52 sn -> aralık doldu

		REQUIRE(updated);
		CHECK(counter.getStats().minFrameTimeMs == doctest::Approx(10.0f));
		CHECK(counter.getStats().maxFrameTimeMs == doctest::Approx(400.0f));
		CHECK(counter.getStats().averageFrameTimeMs == doctest::Approx(130.0f));
		CHECK(counter.getStats().fps == doctest::Approx(4.0f / 0.52f));
	}

	TEST_CASE("her aralık bağımsız hesaplanır (min/max sıfırlanır)") {
		FrameStatsCounter counter(0.5f);
		counter.addFrame(0.6f);	// ilk aralık: tek uzun frame
		CHECK(counter.getStats().maxFrameTimeMs == doctest::Approx(600.0f));

		bool updated = false;
		for (int i = 0; i < 100 && !updated; ++i)
			updated = counter.addFrame(0.02f);
		REQUIRE(updated);
		CHECK(counter.getStats().maxFrameTimeMs == doctest::Approx(20.0f));
		CHECK(counter.getStats().fps == doctest::Approx(50.0f).epsilon(0.01));
	}

	TEST_CASE("reset istatistikleri sıfırlar") {
		FrameStatsCounter counter(0.5f);
		counter.addFrame(1.0f);
		counter.reset();
		CHECK(counter.getStats().fps == 0.0f);
		CHECK_FALSE(counter.addFrame(0.1f));
	}

	TEST_CASE("frame aşamalarının ortalaması (GPU bekleme / CPU / gönderme)") {
		FrameStatsCounter counter(0.5f);
		counter.addFrame(0.25f, { 0.05f, 0.15f, 0.05f });
		const bool updated = counter.addFrame(0.25f, { 0.15f, 0.05f, 0.05f });
		REQUIRE(updated);
		CHECK(counter.getStats().waitMs == doctest::Approx(100.0f));
		CHECK(counter.getStats().cpuMs == doctest::Approx(100.0f));
		CHECK(counter.getStats().submitMs == doctest::Approx(50.0f));

		// Yeni aralık öncekinin toplamını taşımaz.
		counter.addFrame(0.6f, { 0.0f, 0.6f, 0.0f });
		CHECK(counter.getStats().cpuMs == doctest::Approx(600.0f));
		CHECK(counter.getStats().waitMs == doctest::Approx(0.0f));
	}
}
