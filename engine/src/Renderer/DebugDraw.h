#pragma once
#include "Core/Base.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <span>

namespace Catalyst {
	class Transform;

	// Anlık debug çizimi (roadmap 3.7): Unity'deki Debug.DrawLine / Gizmos karşılığı. Frame içinde istendiği yerden
	// çağrılır; çizgiler SceneRenderer sahneyi çizerken tek bir draw call'da çizilir ve frame sonunda silinir.
	// Not: sahne çizildikten sonra eklenen çizgiler görünmez (Application frame sonunda temizler).
	// Renkler sRGB'dir (ImGui renk seçicileriyle aynı). Yalnızca ana thread'den çağrılmalı.
	namespace DebugDraw {
		struct LineVertex {
			glm::vec3 position;
			uint32_t color;		// RGBA8 (sRGB)
		};

		CATALYST_API void line(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		CATALYST_API void ray(const glm::vec3& origin, const glm::vec3& direction, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		// Ucunda ok başı olan çizgi.
		CATALYST_API void arrow(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		// Eksen hizalı kutu.
		CATALYST_API void box(const glm::vec3& center, const glm::vec3& halfExtents, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		// matrix ile dönüştürülmüş birim kutu ([-0.5, 0.5]^3).
		CATALYST_API void box(const glm::mat4& matrix, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		CATALYST_API void circle(const glm::vec3& center, const glm::vec3& normal, float radius, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f }, uint32_t segments = 32);
		// Üç dik çember (tel kafes küre).
		CATALYST_API void sphere(const glm::vec3& center, float radius, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f }, uint32_t segments = 32);
		// Bir kameranın görüş hacmi: viewProjection'ın tersiyle NDC küpünün (derinlik 0..1) köşeleri.
		CATALYST_API void frustum(const glm::mat4& viewProjection, const glm::vec4& color = { 1.0f, 1.0f, 1.0f, 1.0f });
		// XZ düzleminde ızgara (her `majorEvery` çizgide bir daha parlak).
		CATALYST_API void grid(const glm::vec3& center, float size, float spacing, const glm::vec4& color = { 0.5f, 0.5f, 0.5f, 0.5f }, uint32_t majorEvery = 10);
		// Transform'un eksenleri dünyada (X kırmızı, Y yeşil, Z mavi; +Z = arkası).
		CATALYST_API void axes(const Transform& transform, float size = 1.0f);

		// --- Motor içi ---
		CATALYST_API std::span<const LineVertex> getVertices();
		CATALYST_API void clear();
	}
}
