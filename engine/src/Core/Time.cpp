#include "Core/Time.h"

#include <algorithm>
#include <cmath>
#include <chrono>

using namespace Catalyst;

namespace {
	using Clock = std::chrono::steady_clock;
	Clock::time_point s_startTime = Clock::now();
	Clock::time_point s_lastFrameTime = s_startTime;
}

// --- FrameStatsCounter ---

bool FrameStatsCounter::addFrame(float frameTimeSeconds, const FramePhases& phases) {
	if (m_frameCount == 0) {
		m_minFrameTime = frameTimeSeconds;
		m_maxFrameTime = frameTimeSeconds;
	}
	else {
		m_minFrameTime = std::min(m_minFrameTime, frameTimeSeconds);
		m_maxFrameTime = std::max(m_maxFrameTime, frameTimeSeconds);
	}
	m_accumulatedTime += frameTimeSeconds;
	m_accumulatedPhases.waitSeconds += phases.waitSeconds;
	m_accumulatedPhases.cpuSeconds += phases.cpuSeconds;
	m_accumulatedPhases.submitSeconds += phases.submitSeconds;
	++m_frameCount;

	if (m_accumulatedTime < m_sampleInterval)
		return false;

	const float toAverageMs = 1000.0f / static_cast<float>(m_frameCount);
	m_stats.fps = static_cast<float>(m_frameCount) / m_accumulatedTime;
	m_stats.averageFrameTimeMs = m_accumulatedTime * toAverageMs;
	m_stats.minFrameTimeMs = m_minFrameTime * 1000.0f;
	m_stats.maxFrameTimeMs = m_maxFrameTime * 1000.0f;
	m_stats.waitMs = m_accumulatedPhases.waitSeconds * toAverageMs;
	m_stats.cpuMs = m_accumulatedPhases.cpuSeconds * toAverageMs;
	m_stats.submitMs = m_accumulatedPhases.submitSeconds * toAverageMs;

	m_accumulatedTime = 0.0f;
	m_accumulatedPhases = {};
	m_frameCount = 0;
	return true;
}

void FrameStatsCounter::reset() {
	m_accumulatedTime = 0.0f;
	m_accumulatedPhases = {};
	m_frameCount = 0;
	m_minFrameTime = m_maxFrameTime = 0.0f;
	m_stats = {};
}

// --- Uygulamanın frame istatistikleri ---

FrameStatsCounter& Catalyst::getFrameStatsCounter() {
	static FrameStatsCounter counter;
	return counter;
}

const FrameStats& Catalyst::getFrameStats() {
	return getFrameStatsCounter().getStats();
}

// --- Time ---

Timestep Time::getDeltaTime() { return Timestep(s_deltaTime.getSeconds() * s_timeScale); }
Timestep Time::getUnscaledDeltaTime() { return s_deltaTime; }
double Time::getElapsedTime() { return s_elapsedTime; }
uint64_t Time::getFrameCount() { return s_frameCount; }
float Time::getTimeScale() { return s_timeScale; }

void Time::setTimeScale(float scale) {
	s_timeScale = std::isfinite(scale) ? std::clamp(scale, 0.0f, MaxTimeScale) : 1.0f;
}

void Time::reset() {
	s_startTime = Clock::now();
	s_lastFrameTime = s_startTime;
	s_deltaTime = 0.0f;
	s_elapsedTime = 0.0;
	s_frameCount = 0;
	getFrameStatsCounter().reset();
}

float Time::beginFrame() {
	const Clock::time_point now = Clock::now();
	const float delta = std::chrono::duration<float>(now - s_lastFrameTime).count();
	s_lastFrameTime = now;

	s_deltaTime = std::min(delta, MaxDeltaTime);
	s_elapsedTime = std::chrono::duration<double>(now - s_startTime).count();
	++s_frameCount;
	return delta;
}
