#pragma once
#include "Core/Base.h"

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace Catalyst {
	enum class LogLevel : uint8_t { Trace, Debug, Info, Warn, Error, Critical };

	struct LogEntry {
		uint64_t sequence = 0;	// artan sıra numarası: okuyucu "en son nerede kaldım" bilgisini bununla tutar
		LogLevel level = LogLevel::Info;
		std::string time;		// "HH:MM:SS.mmm"
		std::string logger;		// "CATALYST" / "SANDBOX"
		std::string message;
	};

	// Son mesajların bellekteki kopyası (debug UI'daki log konsolu, Faz 7'de editörün Console paneli).
	// Log::init kurar; her thread'den yazılabilir.
	class CATALYST_API LogBuffer {
	public:
		static constexpr size_t Capacity = 2000;

		void add(LogEntry entry);
		// afterSequence'tan sonraki (daha yeni) kayıtları sırayla ekler.
		void copySince(uint64_t afterSequence, std::vector<LogEntry>& out) const;
		void clear();
		uint64_t getLastSequence() const;
		// clear() çağrısından beri sayılan, seviye başına mesaj sayısı (düşen eski mesajlar dahil).
		uint64_t getCount(LogLevel level) const;
	private:
		mutable std::mutex m_mutex;
		std::deque<LogEntry> m_entries;
		uint64_t m_nextSequence = 1;
		uint64_t m_counts[6]{};
	};
}
