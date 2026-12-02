#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/UUID.h"

#include <cstddef>
#include <memory>

namespace Catalyst {
	class Scene;
	struct AudioSource;
	namespace Detail { struct AudioSourceLink; }

	// Bir sahnenin sesi (roadmap 9.3). Sahne çalışırken (Play) vardır; SceneHost kurar ve her frame'in sonunda (script'lerden ve
	// dünya dönüşümlerinden sonra) günceller:
	//
	//   - AudioSource'ların istekleri (play, stop, pause, resume, playOneShot, setTime) ve ayarları (ses seviyesi, hız, 3D...)
	//     seslere uygulanır; değişiklikler çalarken de geçerli
	//   - playOnStart: kaynak etkin görüldüğünde (oyun başında onCreate'lerden sonra, onStart'lardan önce; sonradan oluşan ya da
	//     yeniden etkinleşen nesnede frame sonunda); o arada play/stop/pause çağrıldıysa uygulanmaz
	//   - nesne pasifleşir, silinir ya da bileşen kaldırılırsa sesleri durur; çalarken clip değişirse ses durur
	//   - clip yükleniyorsa ses yüklenince başlar; bulunamazsa bir kez uyarı
	//   - duyan: etkin ilk AudioListener, yoksa oyunu çizen kamera, o da yoksa sahnenin merkezi
	//
	// Duraklatma süreç çapında (AudioEngine::setGamePaused): editör Pause'da çağırır.
	class CATALYST_API AudioWorld {
	public:
		explicit AudioWorld(Scene& scene);
		~AudioWorld();
		AudioWorld(const AudioWorld&) = delete;
		AudioWorld& operator=(const AudioWorld&) = delete;

		void update();
		// Audio::playClipAtPoint: noktada bir kez (3D, Effects grubu).
		void playClipAtPoint(UUID clip, const Vector3& position, float volume);
		// Çalan seslerin sayısı (istatistik, testler).
		size_t getVoiceCount() const;

		// Audio:: fonksiyonlarının kullandığı dünya: o an güncellenen sahneninki (SceneHost kapsamla kurar).
		static AudioWorld* getCurrent();
		class CATALYST_API CurrentScope {
		public:
			explicit CurrentScope(AudioWorld* world);
			~CurrentScope();
			CurrentScope(const CurrentScope&) = delete;
			CurrentScope& operator=(const CurrentScope&) = delete;
		private:
			AudioWorld* m_previous;
		};
	private:
		// AudioSource'un özel durumu (istekler, çalma konumu).
		static Detail::AudioSourceLink& getLink(AudioSource& source);

		struct Impl;
		std::unique_ptr<Impl> m_impl;
	};
}
