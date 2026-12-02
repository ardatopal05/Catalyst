#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Catalyst {
	// Bir animasyon kanalının hedeflediği değer.
	enum class AnimationProperty : uint8_t { Position, Rotation, Scale };
	enum class AnimationInterpolation : uint8_t { Step, Linear, CubicSpline };

	// Tek bir nesnenin tek bir değerinin zamana bağlı değişimi (glTF animasyon kanalı + örnekleyicisi).
	struct AnimationChannel {
		// Hedef nesnenin Animator'ın nesnesine göre yolu: çocuk adları '/' ile ("Armature/Bone0/Bone1"). Boş: Animator'ın kendisi.
		std::string path;
		AnimationProperty property = AnimationProperty::Position;
		AnimationInterpolation interpolation = AnimationInterpolation::Linear;
		std::vector<float> times;		// artan, saniye
		// Konum/ölçek: xyz; dönüş: xyzw (quaternion). CubicSpline'da anahtar başına üç değer: giriş teğeti, değer, çıkış teğeti.
		std::vector<glm::vec4> values;
	};

	// Bir animasyon klibi (AnimationClip asset'inin verisi; modelin alt asset'i). Değişmez ve paylaşılır.
	struct CATALYST_API AnimationClipData {
		std::string name;
		float length = 0.0f;			// en son anahtarın zamanı (saniye)
		std::vector<AnimationChannel> channels;

		// Kanalın time anındaki değeri (ilk anahtardan önce ilki, sondan sonra sonuncusu). Dönüşler normalize.
		static glm::vec4 sample(const AnimationChannel& channel, float time);
		// length'i kanallardan hesaplar.
		void computeLength();
	};
}
