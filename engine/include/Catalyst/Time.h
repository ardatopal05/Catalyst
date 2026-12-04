#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Timestep.h"

#include <cstdint>

namespace Catalyst {
	// Zaman: frame süresi, geçen süre, frame sayısı, zaman ölçeği. Motor her frame başında günceller.
	class CATALYST_API Time {
	public:
		// Son frame'in süresi (saniye), zaman ölçeğiyle çarpılmış. Hareketi frame hızından bağımsız yapmak için çarpılır:
		// position += hız * Time::getDeltaTime(). Uzun duraklamalardan sonra (ör. debugger) MaxDeltaTime ile sınırlanır.
		static Timestep getDeltaTime();
		// Son frame'in gerçek süresi: zaman ölçeğinden etkilenmez (oyun durmuşken çalışan menü animasyonları).
		static Timestep getUnscaledDeltaTime();
		// Uygulama başlangıcından beri geçen gerçek süre (saniye).
		static double getElapsedTime();
		// Başlangıçtan beri çizilen frame sayısı (ilk frame'de 1).
		static uint64_t getFrameCount();

		// Oyun zamanının hızı: 1 normal, 0.5 yavaş çekim, 0 durur (onUpdate'lere 0 gelir, fizik ve animasyonlar durur).
		// Arayüz ve girdi çalışmaya devam eder. Oyun her başladığında 1'dir.
		static float getTimeScale();
		static void setTimeScale(float scale);

		static constexpr float MaxDeltaTime = 0.25f;
		static constexpr float MaxTimeScale = 100.0f;
	private:
		friend class Application;
		friend class SceneHost;
		static void reset();
		// Frame süresini ölçer; sınırlanmamış süreyi (saniye) döner.
		static float beginFrame();

		static inline Timestep s_deltaTime = 0.0f;
		static inline double s_elapsedTime = 0.0;
		static inline uint64_t s_frameCount = 0;
		static inline float s_timeScale = 1.0f;
	};
}
