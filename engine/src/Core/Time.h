#pragma once
#include "Core/Base.h"
#include "Core/Timestep.h"

#include <cstdint>

namespace Catalyst {
	// Belirli bir örnekleme aralığındaki frame performansının özeti.
	struct FrameStats {
		float fps = 0.0f;
		float averageFrameTimeMs = 0.0f;	// aralıktaki ortalama frame süresi
		float minFrameTimeMs = 0.0f;
		float maxFrameTimeMs = 0.0f;		// takılmaları (spike) gösterir; ortalama bunları gizler
	};

	// Frame sürelerini toplayıp her örnekleme aralığında (varsayılan 0.5 sn) bir FrameStats üretir.
	// Tek tek frame süreleri çok gürültülü olduğu için ekranda ortalama gösterilir.
	class CATALYST_API FrameStatsCounter {
	public:
		explicit FrameStatsCounter(float sampleIntervalSeconds = 0.5f) : m_sampleInterval(sampleIntervalSeconds) {}

		// Bir frame'in süresini (saniye, sınırlanmamış) ekler. Örnekleme aralığı dolduysa
		// istatistikleri günceller ve true döner.
		bool addFrame(float frameTimeSeconds);
		const FrameStats& getStats() const { return m_stats; }
		void reset();
	private:
		float m_sampleInterval;
		float m_accumulatedTime = 0.0f;
		uint32_t m_frameCount = 0;
		float m_minFrameTime = 0.0f;
		float m_maxFrameTime = 0.0f;
		FrameStats m_stats;
	};

	// Unity'deki Time sınıfının karşılığı. Application her frame başında günceller.
	class CATALYST_API Time {
	public:
		// Son frame'in süresi (saniye). Debugger'da beklemek gibi uzun duraklamalardan sonra
		// fizik/animasyon patlamasın diye MaxDeltaTime ile sınırlanır.
		static Timestep getDeltaTime() { return s_deltaTime; }
		// Uygulama başlangıcından beri geçen gerçek süre (saniye, sınırlanmamış).
		static double getElapsedTime() { return s_elapsedTime; }
		// Başlangıçtan beri işlenen frame sayısı (ilk frame'de 1).
		static uint64_t getFrameCount() { return s_frameCount; }
		// Son örnekleme aralığının FPS / frame süresi özeti (yarım saniyede bir güncellenir).
		// Pencere başlığı ve Faz 3'teki debug istatistik paneli bunu gösterir.
		static const FrameStats& getFrameStats() { return s_frameStatsCounter.getStats(); }

		static constexpr float MaxDeltaTime = 0.25f;
	private:
		friend class Application;
		static void reset();
		// Frame istatistikleri bu frame'de güncellendiyse true döner.
		static bool beginFrame();

		static Timestep s_deltaTime;
		static double s_elapsedTime;
		static uint64_t s_frameCount;
		static FrameStatsCounter s_frameStatsCounter;
	};
}
