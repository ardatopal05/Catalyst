#pragma once
#include "Core/Base.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

namespace Catalyst {
	// Fiziksel atmosfer modeli (Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique";
	// Dünya değerleri). Birimler kilometre: gezegenin merkezi orijinde, yer yüzeyi BottomRadius'ta, atmosferin sonu
	// TopRadius'ta. Sahnenin y = 0 düzlemi yer yüzeyidir, dünya birimi metre.
	//
	// Işık: Rayleigh saçılması (havanın molekülleri; mavi gökyüzü), Mie saçılması ve emilimi (pus, toz; güneşin
	// etrafındaki parlama), ozon emilimi (alacakaranlıkta gökyüzünün mavisi). Shader tarafı: Atmosphere.hlsli.
	struct CATALYST_API AtmosphereParams {
		// Atmosphere.hlsli'deki AtmosphereParams ile aynı düzen (80 bayt).
		glm::vec4 rayleighScattering;	// xyz: 1/km (deniz seviyesinde), w: yoğunluğun ölçek yüksekliği (km)
		glm::vec4 mieScattering;		// xyz: 1/km, w: ölçek yüksekliği (km)
		glm::vec4 mieExtinction;		// xyz: 1/km, w: Mie faz fonksiyonunun g'si (öne saçılma)
		glm::vec4 ozoneAbsorption;		// xyz: 1/km (en yoğun yerde), w: en yoğun yükseklik (km)
		glm::vec4 radii;				// x: yer yüzeyi, y: atmosferin sonu (km), z: ozon katmanının yarı kalınlığı, w: yerin yansıtması

		static constexpr float BottomRadius = 6360.0f;
		static constexpr float TopRadius = 6460.0f;

		// haze: pusun (Mie) çarpanı; 1 açık bir gün, büyük = puslu, 0 = yalnızca hava.
		static AtmosphereParams earth(float haze = 1.0f);
	};

	namespace Atmosphere {
		// Sahnedeki y yüksekliğinin (metre) atmosferdeki yüksekliği (km; yerin altı 0'a kırpılır).
		CATALYST_API float altitudeKm(float worldY);
		// Yüksekliği altitudeKm olan bir noktadan direction (normalize, +Y yukarı) yönünde atmosferin dışına kadar
		// geçirgenlik: o yönden gelen ışığın ulaşan payı (rgb). Işın yere çarpıyorsa 0.
		CATALYST_API glm::vec3 transmittance(const AtmosphereParams& atmosphere, float altitudeKm, const glm::vec3& direction);
		// Güneş diskinin katı açısı (steradyan): açısal çapı derece.
		CATALYST_API float sunSolidAngle(float angularDiameterDegrees);
	}
}
