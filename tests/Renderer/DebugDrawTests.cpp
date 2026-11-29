#include <doctest/doctest.h>
#include "Renderer/DebugDraw.h"
#include "Catalyst/Scene/Transform.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/epsilon.hpp>

#include <algorithm>
#include <cmath>

using namespace Catalyst;

TEST_SUITE("DebugDraw") {
	TEST_CASE("çizgiler köşe çiftleri olarak birikir, clear temizler") {
		DebugDraw::clear();
		DebugDraw::line({ 0, 0, 0 }, { 1, 2, 3 }, { 1.0f, 0.0f, 0.0f, 1.0f });
		auto vertices = DebugDraw::getVertices();
		REQUIRE(vertices.size() == 2);
		CHECK(vertices[1].position == glm::vec3(1, 2, 3));
		CHECK(vertices[0].color == 0xFF0000FFu);	// RGBA8: R düşük baytta

		DebugDraw::box({ 0, 0, 0 }, { 1, 1, 1 });
		CHECK(DebugDraw::getVertices().size() == 2 + 24);	// 12 kenar
		DebugDraw::clear();
		CHECK(DebugDraw::getVertices().empty());
	}

	TEST_CASE("şekillerin köşe sayıları") {
		DebugDraw::clear();
		DebugDraw::sphere({ 0, 0, 0 }, 1.0f, { 1, 1, 1, 1 }, 16);
		CHECK(DebugDraw::getVertices().size() == 3 * 16 * 2);
		DebugDraw::clear();
		DebugDraw::arrow({ 0, 0, 0 }, { 0, 1, 0 });
		CHECK(DebugDraw::getVertices().size() == 5 * 2);
		DebugDraw::clear();
		DebugDraw::axes(Transform{}, 2.0f);
		auto axes = DebugDraw::getVertices();
		REQUIRE(axes.size() == 6);
		CHECK(axes[1].position == glm::vec3(2, 0, 0));
		CHECK(axes[3].position == glm::vec3(0, 2, 0));
		CHECK(axes[5].position == glm::vec3(0, 0, 2));
		DebugDraw::clear();
		DebugDraw::arrow({ 1, 1, 1 }, { 1, 1, 1 });	// sıfır uzunluk: yalnızca çizgi
		CHECK(DebugDraw::getVertices().size() == 2);
		DebugDraw::clear();
	}

	TEST_CASE("frustum köşeleri viewProjection'ın tersinden (derinlik 0..1)") {
		DebugDraw::clear();
		// Ortografik [-1,1]x[-1,1], yakın 1 uzak 3: köşeler z = -1 ve z = -3'te
		const glm::mat4 projection = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 3.0f);
		DebugDraw::frustum(projection);
		auto vertices = DebugDraw::getVertices();
		REQUIRE(vertices.size() == 24);
		float minZ = 0.0f, maxZ = -100.0f;
		for (const auto& vertex : vertices) {
			minZ = std::min(minZ, vertex.position.z);
			maxZ = std::max(maxZ, vertex.position.z);
			CHECK(std::abs(vertex.position.x) == doctest::Approx(1.0f));
		}
		CHECK(minZ == doctest::Approx(-3.0f));
		CHECK(maxZ == doctest::Approx(-1.0f));
		DebugDraw::clear();
	}
}
