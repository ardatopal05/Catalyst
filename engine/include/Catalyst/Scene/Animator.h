#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace Catalyst {
	class AnimationSystem;

	namespace Detail {
		// Animator'ın oyundaki durumu (motor tutar). Kopyalanmaz: kopya (Play, instantiate) baştan başlar.
		struct AnimatorLink {
			struct Track {
				UUID clip = UUID::invalid();
				float time = 0.0f;
				bool loop = true;
				std::vector<uint32_t> targets;	// kanal başına hedef nesne (bulunamazsa UINT32_MAX)
				uint64_t boundVersion = 0;		// targets'ın çözüldüğü hiyerarşi sürümü (0: çözülmedi)
			};
			Track current;
			Track previous;					// geçişte (fade) sönen klip
			float fadeDuration = 0.0f;
			float fadeElapsed = 0.0f;
			bool playing = false;
			bool fading = false;
			bool commanded = false;			// play/stop çağrıldı: etkinleşmede playOnStart uygulanmaz
			bool wasActive = false;

			AnimatorLink() = default;
			AnimatorLink(const AnimatorLink&) {}
			AnimatorLink& operator=(const AnimatorLink&) { return *this; }
		};
	}

	// Nesnenin ve alt nesnelerinin animasyonunu oynatır (Unity'deki Animator). Klipler bir modelden gelir (glTF
	// animasyonları); model sahneye eklenince kökünde bütün klipleriyle bir Animator olur. Klip, nesneleri Animator'ın
	// nesnesine göre yollarıyla (alt nesnelerin adları) bulur ve Transform'larını değiştirir. Yalnızca oyun çalışırken.
	//
	//   Animator* animator = getComponent<Animator>();
	//   animator->play("Walk", 0.2f);              // 0.2 saniyede yumuşak geçiş; zaten çalıyorsa bir şey yapmaz
	//   animator->play("Attack", 0.1f, false);     // bir kez (sonunda son karede durur)
	//   if (!animator->isPlaying("Attack")) animator->play("Idle", 0.2f);
	struct Animator {
		std::vector<AnimationClip> clips;	// adıyla oynatılabilen klipler
		bool playOnStart = true;			// oyun başlayınca ilk klibi döngüde oynatır
		float speed = 1.0f;					// 1 normal, 2 iki kat hızlı, 0 durur, negatif geriye

		// Klibi oynatır. fadeSeconds > 0 ise o sürede önceki klipten yumuşakça geçer. Aynı klip zaten çalıyorsa bir şey yapmaz
		// (her frame çağrılabilir; baştan başlatmak için setTime(0)). loop false ise sonunda son karede durur.
		CATALYST_API void play(std::string_view clipName, float fadeSeconds = 0.0f, bool loop = true);
		CATALYST_API void play(const AnimationClip& clip, float fadeSeconds = 0.0f, bool loop = true);
		// Durdurur: nesneler o anki duruşlarında kalır.
		CATALYST_API void stop();
		CATALYST_API bool isPlaying() const;
		CATALYST_API bool isPlaying(std::string_view clipName) const;
		CATALYST_API AnimationClip getCurrentClip() const;
		// Çalan klipteki konum (saniye; döngüde her turda baştan) ve klibin uzunluğuna oranı (0..1).
		CATALYST_API float getTime() const;
		CATALYST_API void setTime(float seconds);
		CATALYST_API float getNormalizedTime() const;
	private:
		friend class AnimationSystem;
		Detail::AnimatorLink m_link;
	};

	template<>
	struct Detail::ComponentIdOf<Animator> {
		static constexpr ComponentId value = ComponentId::Animator;
	};
}
