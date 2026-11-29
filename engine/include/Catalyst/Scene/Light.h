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

	// Işık bileşeni.
	struct Light {
		LightType type = LightType::Point;
		Color color = Color::white;
		float intensity = 1.0f;
		float range = 10.0f;		// Point / Spot: ışığın ulaştığı mesafe (birim)
		float spotAngle = 30.0f;	// Spot: koninin tam açısı (derece)
	};

	template<>
	struct Detail::ComponentIdOf<Light> {
		static constexpr ComponentId value = ComponentId::Light;
	};
}
