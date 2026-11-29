#include "Renderer/DebugDraw.h"
#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

using namespace Catalyst;

namespace {
	// Kontrolsüz büyümeye karşı üst sınır (ör. her frame milyonlarca çizgi ekleyen bir hata).
	constexpr size_t MaxVertices = 1u << 21;

	std::vector<DebugDraw::LineVertex>& vertices() {
		static std::vector<DebugDraw::LineVertex> s_vertices;
		return s_vertices;
	}

	uint32_t packColor(const glm::vec4& color) {
		const glm::vec4 c = glm::clamp(color, 0.0f, 1.0f) * 255.0f + 0.5f;
		return static_cast<uint32_t>(c.r) | (static_cast<uint32_t>(c.g) << 8) | (static_cast<uint32_t>(c.b) << 16) | (static_cast<uint32_t>(c.a) << 24);
	}

	void addLine(const glm::vec3& a, const glm::vec3& b, uint32_t color) {
		auto& list = vertices();
		if (list.size() + 2 > MaxVertices)
			return;
		list.push_back({ a, color });
		list.push_back({ b, color });
	}

	// normal'e dik iki birim vektör.
	void basis(const glm::vec3& normal, glm::vec3& u, glm::vec3& v) {
		const glm::vec3 n = glm::normalize(normal);
		const glm::vec3 helper = std::abs(n.y) < 0.99f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
		u = glm::normalize(glm::cross(helper, n));
		v = glm::cross(n, u);
	}

	void boxFromCorners(const std::array<glm::vec3, 8>& c, uint32_t color) {
		// Köşe indeksi: bit0 = x, bit1 = y, bit2 = z
		constexpr std::array<std::array<int, 2>, 12> edges = { {
			{ 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 },	// x boyunca
			{ 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 },	// y boyunca
			{ 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },	// z boyunca
		} };
		for (const auto& edge : edges)
			addLine(c[edge[0]], c[edge[1]], color);
	}
}

void DebugDraw::line(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color) {
	addLine(from, to, packColor(color));
}

void DebugDraw::ray(const glm::vec3& origin, const glm::vec3& direction, const glm::vec4& color) {
	addLine(origin, origin + direction, packColor(color));
}

void DebugDraw::arrow(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color) {
	const uint32_t packed = packColor(color);
	addLine(from, to, packed);
	const glm::vec3 direction = to - from;
	const float length = glm::length(direction);
	if (length < 1.0e-6f)
		return;
	glm::vec3 u, v;
	basis(direction, u, v);
	const glm::vec3 back = to - direction / length * (length * 0.15f);
	const float spread = length * 0.06f;
	addLine(to, back + u * spread, packed);
	addLine(to, back - u * spread, packed);
	addLine(to, back + v * spread, packed);
	addLine(to, back - v * spread, packed);
}

void DebugDraw::box(const glm::vec3& center, const glm::vec3& halfExtents, const glm::vec4& color) {
	std::array<glm::vec3, 8> corners;
	for (int i = 0; i < 8; ++i)
		corners[i] = center + halfExtents * glm::vec3((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f);
	boxFromCorners(corners, packColor(color));
}

void DebugDraw::box(const glm::mat4& matrix, const glm::vec4& color) {
	std::array<glm::vec3, 8> corners;
	for (int i = 0; i < 8; ++i)
		corners[i] = glm::vec3(matrix * glm::vec4((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f, 1.0f));
	boxFromCorners(corners, packColor(color));
}

void DebugDraw::circle(const glm::vec3& center, const glm::vec3& normal, float radius, const glm::vec4& color, uint32_t segments) {
	if (glm::dot(normal, normal) < 1.0e-12f)
		return;
	segments = std::max(segments, 3u);
	const uint32_t packed = packColor(color);
	glm::vec3 u, v;
	basis(normal, u, v);
	glm::vec3 previous = center + u * radius;
	for (uint32_t i = 1; i <= segments; ++i) {
		const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(segments);
		const glm::vec3 point = center + (u * std::cos(angle) + v * std::sin(angle)) * radius;
		addLine(previous, point, packed);
		previous = point;
	}
}

void DebugDraw::sphere(const glm::vec3& center, float radius, const glm::vec4& color, uint32_t segments) {
	circle(center, { 1.0f, 0.0f, 0.0f }, radius, color, segments);
	circle(center, { 0.0f, 1.0f, 0.0f }, radius, color, segments);
	circle(center, { 0.0f, 0.0f, 1.0f }, radius, color, segments);
}

void DebugDraw::frustum(const glm::mat4& viewProjection, const glm::vec4& color) {
	const glm::mat4 inverse = glm::inverse(viewProjection);
	std::array<glm::vec3, 8> corners;
	for (int i = 0; i < 8; ++i) {
		const glm::vec4 ndc((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : 0.0f, 1.0f);
		const glm::vec4 world = inverse * ndc;
		corners[i] = glm::vec3(world) / world.w;
	}
	boxFromCorners(corners, packColor(color));
}

void DebugDraw::grid(const glm::vec3& center, float size, float spacing, const glm::vec4& color, uint32_t majorEvery) {
	if (spacing <= 0.0f || size <= 0.0f)
		return;
	const auto lines = static_cast<int>(size / spacing / 2.0f);
	const uint32_t minor = packColor(color);
	const uint32_t major = packColor(glm::vec4(glm::min(glm::vec3(color) * 1.6f, glm::vec3(1.0f)), std::min(color.a * 1.5f, 1.0f)));
	const float half = static_cast<float>(lines) * spacing;
	for (int i = -lines; i <= lines; ++i) {
		const float offset = static_cast<float>(i) * spacing;
		const uint32_t lineColor = (majorEvery > 0 && i % static_cast<int>(majorEvery) == 0) ? major : minor;
		addLine(center + glm::vec3(offset, 0.0f, -half), center + glm::vec3(offset, 0.0f, half), lineColor);
		addLine(center + glm::vec3(-half, 0.0f, offset), center + glm::vec3(half, 0.0f, offset), lineColor);
	}
}

void DebugDraw::axes(const Transform& transform, float size) {
	const glm::vec3 position = toGlm(transform.getWorldPosition());
	addLine(position, position + toGlm(transform.right()) * size, packColor({ 1.0f, 0.2f, 0.2f, 1.0f }));
	addLine(position, position + toGlm(transform.up()) * size, packColor({ 0.2f, 1.0f, 0.2f, 1.0f }));
	addLine(position, position - toGlm(transform.forward()) * size, packColor({ 0.3f, 0.5f, 1.0f, 1.0f }));
}

std::span<const DebugDraw::LineVertex> DebugDraw::getVertices() {
	return vertices();
}

void DebugDraw::clear() {
	vertices().clear();
}
