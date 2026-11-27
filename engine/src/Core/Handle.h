#pragma once
#include <cstdint>

namespace Catalyst {
	template<typename T>
	struct Handle {
		static constexpr uint32_t InvalidIndex = 0xFFFFFFFFu;
		uint32_t index = InvalidIndex;
		uint32_t generation = 0;

		bool isValid() const { return index != InvalidIndex; }
		bool operator==(const Handle& other) const {
			return index == other.index && generation == other.generation;
		}
		bool operator!=(const Handle& other) const { return !(*this == other); }
	};
}