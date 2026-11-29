#pragma once
#include "Core/Base.h"
#include "Catalyst/Time.h"

#include <cstdint>

namespace Catalyst {
	// Belirli bir örnekleme aralığındaki frame performansının özeti.
	struct FrameStats {
		float fps = 0.0f;
		float averageFrameTimeMs = 0.0f;	// aralıktaki ortalama frame süresi
		float minFrameTimeMs = 0.0f;
		float maxFrameTimeMs = 0.0f;		// takılmaları (spike) gösterir; ortalama bunları gizler

		// Frame'in aşamaları (aralıktaki ortalama, ms). Darboğazı gösterir: bekleme büyükse GPU (ya da vsync) yetişemiyor;
		// CPU işi frame süresine yakınsa motor/sürücü CPU'da yetişemiyor.
		float waitMs = 0.0f;		// GPU'nun önceki frame'leri bitirmesini ve swapchain görüntüsünü bekleme
		float cpuMs = 0.0f;			// güncelleme + çizim kaydı + UI (OpenGL'de sürücü çağrıları da burada)
		float submitMs = 0.0f;		// gönderme + present
	};

	// Tek bir frame'in aşama süreleri (saniye); Application ölçer.
	struct FramePhases {
		float waitSeconds = 0.0f;
		float cpuSeconds = 0.0f;
		float submitSeconds = 0.0f;
	};

	// Frame sürelerini toplayıp her örnekleme aralığında (varsayılan 0.5 sn) bir FrameStats üretir.
	// Tek tek frame süreleri çok gürültülü olduğu için ekranda ortalama gösterilir.
	class CATALYST_API FrameStatsCounter {
	public:
		explicit FrameStatsCounter(float sampleIntervalSeconds = 0.5f) : m_sampleInterval(sampleIntervalSeconds) {}

		// Bir frame'in süresini (saniye, sınırlanmamış) ekler. Örnekleme aralığı dolduysa
		// istatistikleri günceller ve true döner.
		bool addFrame(float frameTimeSeconds, const FramePhases& phases = {});
		const FrameStats& getStats() const { return m_stats; }
		void reset();
	private:
		float m_sampleInterval;
		float m_accumulatedTime = 0.0f;
		FramePhases m_accumulatedPhases;
		uint32_t m_frameCount = 0;
		float m_minFrameTime = 0.0f;
		float m_maxFrameTime = 0.0f;
		FrameStats m_stats;
	};

	// Uygulamanın son örnekleme aralığındaki FPS / frame süresi özeti (yarım saniyede bir güncellenir).
	// Pencere başlığı ve debug istatistik paneli bunu gösterir. Application günceller.
	CATALYST_API const FrameStats& getFrameStats();
	CATALYST_API FrameStatsCounter& getFrameStatsCounter();
}
