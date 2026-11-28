#include <doctest/doctest.h>
#include "Core/Log/LogBuffer.h"

#include <string>
#include <vector>

using namespace Catalyst;

TEST_SUITE("LogBuffer") {
	TEST_CASE("kayıtlar sırayla eklenir, copySince yalnızca yenileri verir") {
		LogBuffer buffer;
		buffer.add({ .level = LogLevel::Info, .message = "bir" });
		buffer.add({ .level = LogLevel::Warn, .message = "iki" });
		std::vector<LogEntry> entries;
		buffer.copySince(0, entries);
		REQUIRE(entries.size() == 2);
		CHECK(entries[0].message == "bir");
		CHECK(entries[1].sequence > entries[0].sequence);

		const uint64_t last = buffer.getLastSequence();
		buffer.add({ .level = LogLevel::Error, .message = "üç" });
		std::vector<LogEntry> newer;
		buffer.copySince(last, newer);
		REQUIRE(newer.size() == 1);
		CHECK(newer[0].message == "üç");

		CHECK(buffer.getCount(LogLevel::Warn) == 1);
		CHECK(buffer.getCount(LogLevel::Error) == 1);
		CHECK(buffer.getCount(LogLevel::Trace) == 0);
	}

	TEST_CASE("kapasite aşılınca en eskiler düşer; sayaçlar korunur") {
		LogBuffer buffer;
		for (size_t i = 0; i < LogBuffer::Capacity + 10; ++i)
			buffer.add({ .level = LogLevel::Debug, .message = std::to_string(i) });
		std::vector<LogEntry> entries;
		buffer.copySince(0, entries);
		REQUIRE(entries.size() == LogBuffer::Capacity);
		CHECK(entries.front().message == "10");
		CHECK(buffer.getCount(LogLevel::Debug) == LogBuffer::Capacity + 10);
	}

	TEST_CASE("clear içeriği ve sayaçları siler, sıra numarası devam eder") {
		LogBuffer buffer;
		buffer.add({ .level = LogLevel::Error, .message = "eski" });
		const uint64_t before = buffer.getLastSequence();
		buffer.clear();
		CHECK(buffer.getCount(LogLevel::Error) == 0);
		buffer.add({ .message = "yeni" });
		std::vector<LogEntry> entries;
		buffer.copySince(0, entries);
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].sequence > before);
	}
}
