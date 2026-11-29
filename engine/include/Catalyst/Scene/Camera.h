#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Matrix4.h"
#include "Catalyst/Scene/Entity.h"

#include <cstdint>

namespace Catalyst {
	enum class ProjectionType : uint8_t {
		Perspective,	// uzaktaki küçük görünür (3D)
		Orthographic,	// uzaklık boyutu değiştirmez (2D, strateji, teknik çizim)
	};

	// Kamera bileşeni. Konumu ve yönü entity'nin Transform'undan gelir; transform.forward() yönüne bakar.
	struct CATALYST_API Camera {
		ProjectionType projection = ProjectionType::Perspective;
		float fieldOfView = 60.0f;		// dikey görüş açısı, derece (perspektif)
		float orthographicSize = 5.0f;	// görünen yüksekliğin yarısı, birim (ortografik)
		float nearClip = 0.1f;			// bundan yakını çizilmez
		float farClip = 1000.0f;		// bundan uzağı çizilmez
		// Oyun görüntüsünü (Game view) çizen kamera. Hiçbiri işaretli değilse sahnedeki ilk kamera kullanılır.
		bool primary = false;
		Color backgroundColor{ 0.36f, 0.42f, 0.5f };

		// aspectRatio: görüntünün genişliği / yüksekliği.
		Matrix4 getProjectionMatrix(float aspectRatio) const;
	};

	template<>
	struct Detail::ComponentIdOf<Camera> {
		static constexpr ComponentId value = ComponentId::Camera;
	};
}
