#pragma once
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Matrix4.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <bit>

// Motorun kullanıcıya açık matematik tipleri <-> GLM (motorun iç kodu). Yalnızca motor içinde kullanılır; kullanıcı
// başlıkları GLM görmez (roadmap ilke 12). Bellek düzenleri aynıdır, dönüşümler derleyicide kaybolur.
namespace Catalyst {
	static_assert(sizeof(Vector2) == sizeof(glm::vec2) && sizeof(Vector3) == sizeof(glm::vec3) && sizeof(Vector4) == sizeof(glm::vec4));
	static_assert(sizeof(Matrix4) == sizeof(glm::mat4) && sizeof(Quaternion) == sizeof(glm::quat));

	inline glm::vec2 toGlm(const Vector2& v) { return { v.x, v.y }; }
	inline glm::vec3 toGlm(const Vector3& v) { return { v.x, v.y, v.z }; }
	inline glm::vec4 toGlm(const Vector4& v) { return { v.x, v.y, v.z, v.w }; }
	inline glm::quat toGlm(const Quaternion& q) { return glm::quat(q.w, q.x, q.y, q.z); }	// glm::quat(w, x, y, z)
	inline glm::mat4 toGlm(const Matrix4& m) { return std::bit_cast<glm::mat4>(m); }	// ikisi de sütun düzeninde
	// Renk olduğu gibi (sRGB); linear gerekiyorsa önce Color::toLinear.
	inline glm::vec4 toGlm(const Color& c) { return { c.r, c.g, c.b, c.a }; }

	inline Vector2 fromGlm(const glm::vec2& v) { return { v.x, v.y }; }
	inline Vector3 fromGlm(const glm::vec3& v) { return { v.x, v.y, v.z }; }
	inline Vector4 fromGlm(const glm::vec4& v) { return { v.x, v.y, v.z, v.w }; }
	inline Quaternion fromGlm(const glm::quat& q) { return { q.x, q.y, q.z, q.w }; }
	inline Matrix4 fromGlm(const glm::mat4& m) { return std::bit_cast<Matrix4>(m); }
	inline Color colorFromGlm(const glm::vec4& c) { return { c.r, c.g, c.b, c.a }; }
	inline Color colorFromGlm(const glm::vec3& c) { return { c.r, c.g, c.b, 1.0f }; }
}
