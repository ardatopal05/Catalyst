#include "Core/Time.h"

#include <algorithm>
#include <chrono>

using namespace Catalyst;

namespace {
	using Clock = std::chrono::steady_clock;
	Clock::time_point s_startTime = Clock::now();
	Clock::time_point s_lastFrameTime = s_startTime;
}

// --- FrameStatsCounter ---

bool FrameStatsCounter::addFrame(float frameTimeSeconds) {
	if (m_frameCount == 0) {
		m_minFrameTime = frameTimeSeconds;
		m_maxFrameTime = frameTimeSeconds;
	}
	else {
		m_minFrameTime = std::min(m_minFrameTime, frameTimeSeconds);
		m_maxFrameTime = std::max(m_maxFrameTime, frameTimeSeconds);
	}
	m_accumulatedTime += frameTimeSeconds;
	++m_frameCount;

	if (m_accumulatedTime < m_sampleInterval)
		return false;

	m_stats.fps = static_cast<float>(m_frameCount) / m_accumulatedTime;
	m_stats.averageFrameTimeMs = m_accumulatedTime * 1000.0f / static_cast<float>(m_frameCount);
	m_stats.minFrameTimeMs = m_minFrameTime * 1000.0f;
	m_stats.maxFrameTimeMs = m_maxFrameTime * 1000.0f;

	m_accumulatedTime = 0.0f;
	m_frameCount = 0;
	return true;
}

void FrameStatsCounter::reset() {
	m_accumulatedTime = 0.0f;
	m_frameCount = 0;
	m_minFrameTime = m_maxFrameTime = 0.0f;
	m_stats = {};
}

// --- Time ---

Timestep Time::s_deltaTime = 0.0f;
double Time::s_elapsedTime = 0.0;
uint64_t Time::s_frameCount = 0;
FrameStatsCounter Time::s_frameStatsCounter;

void Time::reset() {
	s_startTime = Clock::now();
	s_lastFrameTime = s_startTime;
	s_deltaTime = 0.0f;
	s_elapsedTime = 0.0;
	s_frameCount = 0;
	s_frameStatsCounter.reset();
}

bool Time::beginFrame() {
	const Clock::time_point now = Clock::now();
	const float delta = std::chrono::duration<float>(now - s_lastFrameTime).count();
	s_lastFrameTime = now;

	s_deltaTime = std::min(delta, MaxDeltaTime);
	s_elapsedTime = std::chrono::duration<double>(now - s_startTime).count();
	++s_frameCount;

	// İstatistikler gerçek (sınırlanmamış) süreyle tutulur: takılmalar gizlenmesin.
	return s_frameStatsCounter.addFrame(delta);
}
