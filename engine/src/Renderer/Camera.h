#pragma once
#include "Core/Base.h"
#include "Math/Transform.h"

#include <glm/glm.hpp>

namespace Catalyst {
	enum class ProjectionType : uint8_t { Perspective, Orthographic };

	// Kameranın projeksiyon verisi. Konum ve yönü bir Transform'dan gelir (Faz 5: CameraComponent + TransformComponent).
	// Projeksiyon sağ el ve derinlik 0..1 (yakın düzlem 0, uzak düzlem 1; bkz. GLM_FORCE_DEPTH_ZERO_TO_ONE).
	struct CATALYST_API Camera {
		ProjectionType projection = ProjectionType::Perspective;
		float fieldOfView = 60.0f;		// dikey, derece (perspektif)
		float orthographicSize = 5.0f;	// görünen yüksekliğin yarısı, dünya birimi (ortografik; Unity ile aynı)
		float nearClip = 0.1f;
		float farClip = 1000.0f;

		glm::mat4 getProjectionMatrix(float aspectRatio) const;
		// Dünya -> kamera uzayı. Ölçek yok sayılır.
		static glm::mat4 getViewMatrix(const Transform& transform);
	};
}
