#include "Core/Log/LogBuffer.h"

#include <algorithm>

using namespace Catalyst;

void LogBuffer::add(LogEntry entry) {
	std::scoped_lock lock(m_mutex);
	entry.sequence = m_nextSequence++;
	++m_counts[static_cast<size_t>(entry.level)];
	m_entries.push_back(std::move(entry));
	if (m_entries.size() > Capacity)
		m_entries.pop_front();
}

void LogBuffer::copySince(uint64_t afterSequence, std::vector<LogEntry>& out) const {
	std::scoped_lock lock(m_mutex);
	// Kayıtlar sıra numarasına göre sıralı: ilk yeni kaydı ikili aramayla bul.
	auto first = std::upper_bound(m_entries.begin(), m_entries.end(), afterSequence,
		[](uint64_t sequence, const LogEntry& entry) { return sequence < entry.sequence; });
	out.insert(out.end(), first, m_entries.end());
}

void LogBuffer::clear() {
	std::scoped_lock lock(m_mutex);
	m_entries.clear();
	std::fill(std::begin(m_counts), std::end(m_counts), 0);
}

uint64_t LogBuffer::getLastSequence() const {
	std::scoped_lock lock(m_mutex);
	return m_nextSequence - 1;
}

uint64_t LogBuffer::getCount(LogLevel level) const {
	std::scoped_lock lock(m_mutex);
	return m_counts[static_cast<size_t>(level)];
}
