#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Scene/Entity.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Catalyst {
	class RenderTarget;
	class Transform;
	struct Camera;

	// Bir sahnenin, bir kameradan, bir hedefe çizimi (roadmap 5.5). Aynı frame'de birden fazla görünüm çizilebilir
	// (editörde Scene ve Game görünümleri, önizlemeler). Ara texture'ları (HDR renk, derinlik) SceneRenderer'ın render
	// graph'ı verir; görünüm yalnızca son görüntünün gideceği yeri söyler.
	//
	// Derinlik GPU'da ters çevrilir (reverse-Z: yakın düzlem 1, uzak düzlem 0; float derinlikte uzakta çok daha
	// hassas). projection standarttır (yakın 0, uzak 1: frustum culling, editör ve arayüz ışınları); GPU'ya
	// gpuProjection gider.
	struct CATALYST_API RenderView {
		// Son görüntü: UNorm, Sampled | ColorAttachment bir texture (ör. RenderTarget'ın rengi). Geçersiz = swapchain.
		RHI::TextureHandle output;
		uint32_t width = 0, height = 0;
		// Görünümün adı (sabit metin): GPU zaman ölçümünde ve editörün Render Grafiği panelinde.
		const char* name = "Görünüm";
		// Debug görünümü: çıktıya sahnenin yerine graph'taki bu texture gösterilir (ör. "SceneDepth"). nullptr = kapalı.
		const char* debugTexture = nullptr;

		glm::mat4 view{ 1.0f };
		glm::mat4 projection{ 1.0f };		// standart derinlik (0 yakın, 1 uzak)
		glm::mat4 gpuProjection{ 1.0f };	// reverse-Z (1 yakın, 0 uzak)
		float nearPlane = 0.1f, farPlane = 1000.0f;
		bool orthographic = false;
		glm::vec3 cameraPosition{ 0.0f };
		// Arka plan: sahnenin gökyüzü (Environment::sky) tek renkse ya da drawSky kapalıysa bu renk.
		Color backgroundColor{ 0.36f, 0.42f, 0.5f };
		// Sahnenin gökyüzü arka plana çizilir (önizlemelerde kapalı: arka plan düz renk, ışık yine gökyüzünden).
		bool drawSky = true;
		// DebugDraw çizgileri (Scene görünümünde açık, Game görünümünde kapalı).
		bool debugDraw = true;
		// Otomatik pozlama zamanla uyum sağlar (göz uyumu). Kapalıyken her frame anında hedefe gelir: tek kare
		// çizimler (önizlemeler, testler) için.
		bool adaptExposure = true;

		glm::mat4 getViewProjection() const { return projection * view; }
		glm::mat4 getGpuViewProjection() const { return gpuProjection * view; }
		float getAspectRatio() const { return height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f; }

		// Kamera ayarları + kameranın dünyadaki konumu ve dönüşü (ölçek yok sayılır); width x height boyutlu bir hedefe.
		static RenderView create(uint32_t width, uint32_t height, const Camera& camera, const glm::vec3& position, const glm::quat& rotation);
		// Transform'un dünya değerleriyle (sahnede değilse yerel değerleriyle).
		static RenderView create(uint32_t width, uint32_t height, const Camera& camera, const Transform& transform);
		// Camera bileşenli bir entity'den. Entity'de Camera yoksa varsayılan kamera ayarları kullanılır.
		static RenderView fromEntity(uint32_t width, uint32_t height, Entity camera);

		// Çıktı bir RenderTarget'ın rengi (boyut ondan).
		static RenderView create(const RenderTarget& output, const Camera& camera, const glm::vec3& position, const glm::quat& rotation);
		static RenderView create(const RenderTarget& output, const Camera& camera, const Transform& transform);
		static RenderView fromEntity(const RenderTarget& output, Entity camera);
	};

	// Dünya -> kamera uzayı: kameranın (ölçeksiz) dünya matrisinin tersi.
	CATALYST_API glm::mat4 makeViewMatrix(const glm::vec3& position, const glm::quat& rotation);
	// Kameranın GPU izdüşümü: Camera::getProjectionMatrix ile aynı ayarlar, ters derinlik (yakın 1, uzak 0).
	CATALYST_API glm::mat4 makeReverseZProjection(const Camera& camera, float aspectRatio);
}
