#pragma once
#include "Catalyst/Export.h"

#include <cstdint>
#include <functional>

namespace Catalyst {
	// 64-bit rastgele kalıcı kimlik. Faz 5'ten itibaren her entity, Faz 6'dan itibaren her asset bir UUID taşır.
	// 0 "geçersiz/boş" anlamına ayrılmıştır; üretilen UUID'ler asla 0 olmaz.
	class CATALYST_API UUID {
	public:
		UUID();											// yeni rastgele UUID
		constexpr explicit UUID(uint64_t value) : m_value(value) {}	// var olanı geri yükleme (ör. dosyadan)

		static constexpr UUID invalid() { return UUID(InvalidValue); }

		constexpr bool isValid() const { return m_value != InvalidValue; }
		constexpr uint64_t getValue() const { return m_value; }
		constexpr explicit operator uint64_t() const { return m_value; }

		constexpr bool operator==(const UUID&) const = default;

		static constexpr uint64_t InvalidValue = 0;
	private:
		uint64_t m_value;
	};
}

template<>
struct std::hash<Catalyst::UUID> {
	size_t operator()(const Catalyst::UUID& uuid) const noexcept { return std::hash<uint64_t>{}(uuid.getValue()); }
};
