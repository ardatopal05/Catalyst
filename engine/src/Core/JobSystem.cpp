#include "Core/JobSystem.h"
#include "Core/Profiler.h"

#include <algorithm>
#include <format>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace Catalyst;

JobSystem::JobSystem(uint32_t workerCount) {
	if (workerCount == 0)
		workerCount = std::max(1u, std::thread::hardware_concurrency() > 1 ? std::thread::hardware_concurrency() - 1 : 1u);
	m_workers.reserve(workerCount);
	for (uint32_t i = 0; i < workerCount; ++i) {
		m_workers.emplace_back([this, i] {
			// Debugger ve profiler'da tanınsın.
			const std::wstring name = std::format(L"Catalyst Job {}", i);
			SetThreadDescription(GetCurrentThread(), name.c_str());
			workerLoop();
		});
	}
}

JobSystem::~JobSystem() {
	{
		std::lock_guard lock(m_mutex);
		m_stopping = true;
	}
	m_wakeWorker.notify_all();
	for (std::thread& worker : m_workers)
		worker.join();
}

void JobSystem::submit(std::function<void()> job) {
	{
		std::lock_guard lock(m_mutex);
		m_queue.push_back(std::move(job));
	}
	m_wakeWorker.notify_one();
}

void JobSystem::waitIdle() {
	std::unique_lock lock(m_mutex);
	m_idle.wait(lock, [this] { return m_queue.empty() && m_running == 0; });
}

void JobSystem::workerLoop() {
	for (;;) {
		std::function<void()> job;
		{
			std::unique_lock lock(m_mutex);
			m_wakeWorker.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
			if (m_queue.empty())
				return;	// durduruluyor ve iş kalmadı
			job = std::move(m_queue.front());
			m_queue.pop_front();
			++m_running;
		}
		{
			CATALYST_PROFILE_SCOPE("Job");
			job();
		}
		{
			std::lock_guard lock(m_mutex);
			--m_running;
			if (m_queue.empty() && m_running == 0)
				m_idle.notify_all();
		}
	}
}
