#include "RHI/CommandList.h"
#include "Core/Log/EngineLog.h"

using namespace Catalyst;
using namespace Catalyst::RHI;

void CommandList::beginTimer(std::string_view name) {
	if (!m_timersSupported)
		return;
	// Açık aralıkların bitişleri için de yer kalmalı.
	uint32_t openZones = 0;
	for (const uint32_t zone : m_timerStack)
		openZones += zone != UINT32_MAX ? 1u : 0u;
	if (m_nextTimerQuery + 2 + openZones > MaxGpuTimersPerFrame * 2) {
		// Aralık yine de açılır (endTimer eşleşsin) ama ölçülmez.
		m_timerStack.push_back(UINT32_MAX);
		return;
	}
	const uint32_t query = m_nextTimerQuery++;
	m_timerZones.push_back({ std::string(name), static_cast<uint32_t>(m_timerStack.size()), query, query });
	m_timerStack.push_back(static_cast<uint32_t>(m_timerZones.size() - 1));
	writeTimestamp(query);
}

void CommandList::endTimer() {
	if (!m_timersSupported)
		return;
	if (m_timerStack.empty()) {
		CATALYST_CORE_ERROR("endTimer: açık bir GPU zaman aralığı yok (beginTimer eksik).");
		return;
	}
	const uint32_t zone = m_timerStack.back();
	m_timerStack.pop_back();
	if (zone == UINT32_MAX)
		return;
	const uint32_t query = m_nextTimerQuery++;
	m_timerZones[zone].endQuery = query;
	writeTimestamp(query);
}
