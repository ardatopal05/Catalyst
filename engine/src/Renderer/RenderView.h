#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Scene/Entity.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Catalyst {
	class RenderTarget;
	class Transform;
	struct Camera;

	// Bir sahnenin, bir kameradan, bir hedefe çizimi (roadmap 5.5). Aynı frame'de birden fazla görünüm çizilebilir:
	// sandbox'ta (ileride editörde) Scene view ve Game view; Faz 7'de materyal önizlemeleri.
	struct CATALYST_API RenderView {
		const RenderTarget* target = nullptr;	// SceneRenderer::ColorFormat + DepthFormat
		glm::mat4 view{ 1.0f };
		glm::mat4 projection{ 1.0f };
		glm::vec3 cameraPosition{ 0.0f };
		Color backgroundColor{ 0.36f, 0.42f, 0.5f };
		// DebugDraw çizgileri (Unity'deki gibi Scene view'da açık, Game view'da kapalı).
		bool debugDraw = true;

		glm::mat4 getViewProjection() const { return projection * view; }

		// Kamera ayarları + kameranın dünyadaki konumu ve dönüşü (ölçek yok sayılır).
		static RenderView create(const RenderTarget& target, const Camera& camera, const glm::vec3& position, const glm::quat& rotation);
		// Transform'un dünya değerleriyle (sahnede değilse yerel değerleriyle).
		static RenderView create(const RenderTarget& target, const Camera& camera, const Transform& transform);
		// Camera bileşenli bir entity'den. Entity'de Camera yoksa varsayılan kamera ayarları kullanılır.
		static RenderView fromEntity(const RenderTarget& target, Entity camera);
	};

	// Dünya -> kamera uzayı: kameranın (ölçeksiz) dünya matrisinin tersi.
	CATALYST_API glm::mat4 makeViewMatrix(const glm::vec3& position, const glm::quat& rotation);
}
