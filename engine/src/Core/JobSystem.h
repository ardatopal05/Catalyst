#pragma once
#include "Core/Base.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace Catalyst {
	// Basit iş parçacığı havuzu + görev kuyruğu (roadmap 6.5). İlk kullanımı asset yükleme: dosya okuma, görüntü çözme ve
	// glTF import'u ana thread'den alınır; GPU'ya yükleme ana thread'de kalır (RHI tek thread'li).
	//
	// İşler sırayla değil, boşta olan ilk işçide çalışır; birbirini beklemez. Bir iş exception fırlatmamalı.
	class CATALYST_API JobSystem {
	public:
		// workerCount 0: donanım thread sayısı - 1 (en az 1; ana thread'e yer kalsın).
		explicit JobSystem(uint32_t workerCount = 0);
		~JobSystem();
		JobSystem(const JobSystem&) = delete;
		JobSystem& operator=(const JobSystem&) = delete;

		void submit(std::function<void()> job);
		// Kuyrukta ve çalışmakta olan bütün işler bitene kadar bekler.
		void waitIdle();
		uint32_t getWorkerCount() const { return static_cast<uint32_t>(m_workers.size()); }
	private:
		void workerLoop();

		std::vector<std::thread> m_workers;
		std::deque<std::function<void()>> m_queue;
		std::mutex m_mutex;
		std::condition_variable m_wakeWorker;
		std::condition_variable m_idle;
		uint32_t m_running = 0;
		bool m_stopping = false;
	};
}
