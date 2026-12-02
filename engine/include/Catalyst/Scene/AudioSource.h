#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Audio.h"
#include "Catalyst/Export.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>
#include <vector>

namespace Catalyst {
	class AudioWorld;

	// 3D seslerde uzaklaştıkça sesin azalması.
	enum class AudioRolloff : uint8_t {
		Logarithmic,	// gerçekçi: minDistance'ın iki katında yarısı, dört katında çeyreği...; maxDistance'tan sonra azalmaz
		Linear,			// minDistance'tan maxDistance'a düz azalır, maxDistance'ta sessiz
	};

	namespace Detail {
		// Ses kaynağının oyundaki durumu (motor tutar). Kopyalanmaz: kopya (Play, instantiate) baştan başlar.
		struct AudioSourceLink {
			enum class State : uint8_t { Stopped, Playing, Paused };
			struct OneShot {
				AudioClip clip;
				float volume = 1.0f;
			};
			State state = State::Stopped;
			bool restart = false;		// play(): baştan başlat
			bool stopOneShots = false;	// stop(): playOneShot sesleri de durur
			bool commanded = false;		// play/stop/pause çağrıldı: etkinleşmede playOnStart uygulanmaz
			bool wasActive = false;		// ses dünyası etkin gördü (etkinleşince playOnStart)
			float time = 0.0f;			// son bilinen çalma konumu (saniye)
			float seek = -1.0f;			// setTime isteği
			std::vector<OneShot> oneShots;

			AudioSourceLink() = default;
			AudioSourceLink(const AudioSourceLink&) {}
			AudioSourceLink& operator=(const AudioSourceLink&) { return *this; }
		};
	}

	// Ses çalan bileşen (Unity'deki AudioSource). Ses yalnızca oyun çalışırken (Play) duyulur; duyan, sahnedeki AudioListener'dır.
	//
	//   AudioSource* source = getComponent<AudioSource>();
	//   source->play();                          // clip'i baştan çalar
	//   source->playOneShot(jumpSound, 0.8f);    // ayrı bir ses olarak üst üste çalar (adım, atış, zıplama)
	//
	// spatial açıksa ses nesnenin konumundan gelir: uzaklaştıkça azalır, sağdaysa sağdan duyulur. Müzik ve arayüz sesleri için
	// kapatın. Nesne pasifleşince ya da silinince sesleri durur.
	struct AudioSource {
		AudioClip clip;
		AudioGroup group = AudioGroup::Effects;
		float volume = 1.0f;			// 0..1
		float pitch = 1.0f;				// çalma hızı: 2 bir oktav ince ve iki kat hızlı, 0.5 bir oktav kalın
		float pan = 0.0f;				// -1 sol, 1 sağ
		bool loop = false;
		bool playOnStart = true;		// oyun başlayınca (onStart'lardan önce), nesne oluşunca ya da etkinleşince çal
		bool spatial = false;			// 3D ses: konumdan gelir, uzaklaştıkça azalır
		float minDistance = 1.0f;		// 3D: bu mesafeye kadar tam ses
		float maxDistance = 50.0f;		// 3D: azalmanın bittiği mesafe
		AudioRolloff rolloff = AudioRolloff::Logarithmic;

		// clip'i baştan çalar (çalıyorsa yeniden başlar).
		CATALYST_API void play();
		CATALYST_API void stop();
		CATALYST_API void pause();
		// pause()'dan devam eder.
		CATALYST_API void resume();
		// play() ile başlayan ses çalıyor mu (duraklatılmışsa false). playOneShot sesleri sayılmaz.
		CATALYST_API bool isPlaying() const;
		// clip'ten bağımsız, üst üste binebilen bir ses; kaynağın ayarlarıyla (grup, 3D, konum), volume ile çarpılarak.
		CATALYST_API void playOneShot(const AudioClip& oneShot, float volumeScale = 1.0f);
		// Çalma konumu (saniye; bir önceki frame'in sonundaki). setTime hemen görünür, ses frame sonunda oraya atlar.
		CATALYST_API float getTime() const;
		CATALYST_API void setTime(float seconds);
	private:
		friend class AudioWorld;
		Detail::AudioSourceLink m_link;
	};

	// Sesleri "duyan" kulak (Unity'deki AudioListener): genelde kameradadır. Sahnede birden fazlaysa aktif olan ilki duyar;
	// hiç yoksa oyunu çizen kamera duyar.
	struct AudioListener {
	private:
		uint8_t m_reserved = 0;	// boş bileşen olmasın (ECS boş tipleri depolamaz)
	};

	template<>
	struct Detail::ComponentIdOf<AudioSource> {
		static constexpr ComponentId value = ComponentId::AudioSource;
	};

	template<>
	struct Detail::ComponentIdOf<AudioListener> {
		static constexpr ComponentId value = ComponentId::AudioListener;
	};
}
