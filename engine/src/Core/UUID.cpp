#include "Catalyst/UUID.h"

#include <random>

using namespace Catalyst;

namespace {
	uint64_t generateUUID() {
		// Her thread kendi üretecini tutar; kilit gerekmez.
		thread_local std::mt19937_64 engine{ std::random_device{}() ^ (static_cast<uint64_t>(std::random_device{}()) << 32) };
		thread_local std::uniform_int_distribution<uint64_t> distribution;

		uint64_t value;
		do {
			value = distribution(engine);
		} while (value == UUID::InvalidValue);
		return value;
	}
}

UUID::UUID() : m_value(generateUUID()) {}
