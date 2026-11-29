#include <doctest/doctest.h>
#include "Catalyst/UUID.h"
#include "Catalyst/Timestep.h"

#include <unordered_set>

using namespace Catalyst;

TEST_SUITE("UUID") {
	TEST_CASE("üretilen UUID geçerlidir (asla 0 değildir)") {
		for (int i = 0; i < 1000; ++i)
			CHECK(UUID().isValid());
	}

	TEST_CASE("üretilen UUID'ler çakışmaz") {
		std::unordered_set<UUID> seen;
		for (int i = 0; i < 10000; ++i)
			CHECK(seen.insert(UUID()).second);
	}

	TEST_CASE("değerden geri yükleme aynı kimliği verir") {
		UUID original;
		UUID restored(original.getValue());
		CHECK(restored == original);
		CHECK(static_cast<uint64_t>(restored) == original.getValue());
	}

	TEST_CASE("invalid() geçersizdir") {
		CHECK_FALSE(UUID::invalid().isValid());
		CHECK(UUID::invalid() == UUID(0));
	}
}

TEST_SUITE("Timestep") {
	TEST_CASE("saniye ve milisaniye dönüşümü") {
		Timestep ts = 0.016f;
		CHECK(ts.getSeconds() == doctest::Approx(0.016f));
		CHECK(ts.getMilliseconds() == doctest::Approx(16.0f));
		CHECK(static_cast<float>(ts) == doctest::Approx(0.016f));
	}

	TEST_CASE("varsayılan değer sıfırdır") {
		CHECK(Timestep().getSeconds() == 0.0f);
	}
}
