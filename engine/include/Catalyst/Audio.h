#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Math/Vector3.h"

#include <cstdint>

namespace Catalyst {
	// Ses grupları (basit mixer): her grubun ayrı ses seviyesi var. Master hepsini etkiler; bir AudioSource Music ya da
	// Effects grubundadır (Master seçilirse yalnızca ana ses seviyesi uygulanır). Başlangıç seviyeleri Proje Ayarları > Ses'te.
	enum class AudioGroup : uint8_t {
		Master,
		Music,
		Effects,
	};

	// Oyunun sesi: AudioSource bileşeninin dışında kalan işler.
	//
	//   Audio::playClipAtPoint(explosion, getTransform().getWorldPosition());   // nesne silinse de sonuna kadar çalar
	//   Audio::setVolume(AudioGroup::Music, 0.5f);                              // ayarlar menüsünden
	namespace Audio {
		// Verilen noktada bir kez çalar (3D, Effects grubu). Toplanan bir nesnenin sesi gibi: nesneyi hemen silebilirsiniz.
		CATALYST_API void playClipAtPoint(const AudioClip& clip, const Vector3& position, float volume = 1.0f);
		// Grubun ses seviyesi (0..1). Oyun çalışırken değiştirilir; editörde her Play proje ayarındaki değerlerle başlar.
		CATALYST_API void setVolume(AudioGroup group, float volume);
		CATALYST_API float getVolume(AudioGroup group);
	}
}
