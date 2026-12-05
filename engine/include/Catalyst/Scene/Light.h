#pragma once
#include "Catalyst/Math/Color.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>

namespace Catalyst {
	enum class LightType : uint8_t {
		Directional,	// güneş gibi: her yere aynı yönden gelir (transform.forward() yönünde); konumu önemsiz
		Point,			// ampul gibi: bir noktadan her yöne, range mesafesine kadar
		Spot,			// el feneri gibi: transform.forward() yönünde, spotAngle açılı bir koni
	};

	// Gölgenin keskinliği ve maliyeti: yüksek çözünürlük daha ince ayrıntı, daha fazla GPU belleği ve süresi.
	enum class ShadowResolution : uint8_t {
		Low,	// Directional 1024, Point/Spot 256 piksel
		Medium,	// Directional 2048, Point/Spot 512 piksel
		High,	// Directional 4096, Point/Spot 1024 piksel
	};

	// Işık bileşeni.
	struct Light {
		LightType type = LightType::Point;
		Color color = Color::white;
		float intensity = 1.0f;
		float range = 10.0f;		// Point / Spot: ışığın ulaştığı mesafe (birim)
		float spotAngle = 30.0f;	// Spot: koninin tam açısı (derece)

		// Gölgeler: ışığın önündeki nesneler arkalarındaki yüzeylere gölge düşürür.
		bool shadows = true;
		ShadowResolution shadowResolution = ShadowResolution::Medium;
		float shadowStrength = 1.0f;	// 0: gölge yok, 1: tam gölge (yalnızca bu ışığın ışığı kesilir)
		float shadowDistance = 80.0f;	// Directional: kameradan bu uzaklığa kadar gölge (birim)
		// Yüzeyin kendi kendini gölgelemesine karşı kaydırmalar (1 = otomatik değer). Yüzeylerde çizgili lekeler varsa
		// artırın; gölge nesneden kopuk görünüyorsa azaltın.
		float shadowBias = 1.0f;
		float shadowNormalBias = 1.0f;
	};

	template<>
	struct Detail::ComponentIdOf<Light> {
		static constexpr ComponentId value = ComponentId::Light;
	};
}
