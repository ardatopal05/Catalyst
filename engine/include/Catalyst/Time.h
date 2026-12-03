#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Timestep.h"

#include <cstdint>

namespace Catalyst {
	// Zaman: frame süresi, geçen süre, frame sayısı. Motor her frame başında günceller.
	class CATALYST_API Time {
	public:
		// Son frame'in süresi (saniye). Hareketi frame hızından bağımsız yapmak için çarpılır:
		// position += hız * Time::getDeltaTime(). Uzun duraklamalardan sonra (ör. debugger) MaxDeltaTime ile sınırlanır.
		static Timestep getDeltaTime() { return s_deltaTime; }
		// Uygulama başlangıcından beri geçen süre (saniye).
		static double getElapsedTime() { return s_elapsedTime; }
		// Başlangıçtan beri çizilen frame sayısı (ilk frame'de 1).
		static uint64_t getFrameCount() { return s_frameCount; }

		static constexpr float MaxDeltaTime = 0.25f;
	private:
		friend class Application;
		static void reset();
		// Frame süresini ölçer; sınırlanmamış süreyi (saniye) döner.
		static float beginFrame();

		static inline Timestep s_deltaTime = 0.0f;
		static inline double s_elapsedTime = 0.0;
		static inline uint64_t s_frameCount = 0;
	};
}
