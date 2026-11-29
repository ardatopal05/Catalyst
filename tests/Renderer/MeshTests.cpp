#include <doctest/doctest.h>
#include "Renderer/GpuMesh.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <string>

using namespace Catalyst;

namespace {
	// Her primitive için ortak kurallar: birim normaller, normale dik birim tangent'lar, saat yönünün tersine
	// sarılmış (normal yönünden bakınca) üçgenler, tek submesh, geçerli sınırlar.
	void checkCommon(const MeshData& mesh, const std::string& name) {
		CAPTURE(name);
		REQUIRE_FALSE(mesh.vertices.empty());
		REQUIRE(mesh.indices.size() % 3 == 0);
		REQUIRE(mesh.submeshes.size() == 1);
		CHECK(mesh.submeshes[0].indexCount == mesh.indices.size());
		CHECK(mesh.bounds.isValid());

		for (const Vertex& vertex : mesh.vertices) {
			CHECK(glm::length(vertex.normal) == doctest::Approx(1.0f).epsilon(1e-3));
			CHECK(glm::length(glm::vec3(vertex.tangent)) == doctest::Approx(1.0f).epsilon(1e-3));
			CHECK(std::abs(glm::dot(vertex.normal, glm::vec3(vertex.tangent))) < 1.0e-3f);
			CHECK(std::abs(vertex.tangent.w) == 1.0f);
		}
		for (size_t i = 0; i < mesh.indices.size(); i += 3) {
			REQUIRE(mesh.indices[i + 2] < mesh.vertices.size());
			const Vertex& a = mesh.vertices[mesh.indices[i]];
			const Vertex& b = mesh.vertices[mesh.indices[i + 1]];
			const Vertex& c = mesh.vertices[mesh.indices[i + 2]];
			const glm::vec3 faceNormal = glm::cross(b.position - a.position, c.position - a.position);
			if (glm::length(faceNormal) > 1.0e-8f)
				CHECK(glm::dot(faceNormal, a.normal + b.normal + c.normal) > 0.0f);
		}
	}

	// Düz yüzlü mesh'lerde tangent, u'nun arttığı yöne; bitangent (cross(N, T) * w) görüntünün yukarısına
	// (v'nin azaldığı yöne) bakmalı. MikkTSpace'in işaret çevirmesinin (glTF UV'leri) doğrulaması.
	void checkTangentFrame(const MeshData& mesh, const std::string& name) {
		CAPTURE(name);
		for (size_t i = 0; i < mesh.indices.size(); i += 3) {
			const Vertex& a = mesh.vertices[mesh.indices[i]];
			const Vertex& b = mesh.vertices[mesh.indices[i + 1]];
			const Vertex& c = mesh.vertices[mesh.indices[i + 2]];
			const glm::vec3 e1 = b.position - a.position, e2 = c.position - a.position;
			const glm::vec2 d1 = b.uv - a.uv, d2 = c.uv - a.uv;
			const float r = 1.0f / (d1.x * d2.y - d2.x * d1.y);
			const glm::vec3 dPdu = (e1 * d2.y - e2 * d1.y) * r;
			const glm::vec3 dPdv = (e2 * d1.x - e1 * d2.x) * r;
			const glm::vec3 tangent(a.tangent);
			const glm::vec3 bitangent = glm::cross(a.normal, tangent) * a.tangent.w;
			CHECK(glm::dot(tangent, glm::normalize(dPdu)) > 0.99f);
			CHECK(glm::dot(bitangent, -glm::normalize(dPdv)) > 0.99f);
		}
	}
}

TEST_SUITE("Mesh") {
	TEST_CASE("üçgen ve dörtgen") {
		const MeshData triangle = Primitives::triangle();
		checkCommon(triangle, "triangle");
		CHECK(triangle.vertices.size() == 3);
		checkTangentFrame(triangle, "triangle");

		const MeshData quad = Primitives::quad();
		checkCommon(quad, "quad");
		CHECK(quad.indices.size() == 6);
		checkTangentFrame(quad, "quad");
	}

	TEST_CASE("küp: 24 köşe, 12 üçgen, 1x1x1") {
		const MeshData cube = Primitives::cube();
		checkCommon(cube, "cube");
		CHECK(cube.vertices.size() == 24);
		CHECK(cube.indices.size() == 36);
		CHECK(cube.bounds.min.x == doctest::Approx(-0.5f));
		CHECK(cube.bounds.max.y == doctest::Approx(0.5f));
		checkTangentFrame(cube, "cube");
	}

	TEST_CASE("düzlem: XZ'de, +Y'ye bakar, UV döşeme") {
		const MeshData plane = Primitives::plane(10.0f, 4, 2.0f);
		checkCommon(plane, "plane");
		CHECK(plane.vertices.size() == 25);
		CHECK(plane.indices.size() == 4 * 4 * 6);
		for (const Vertex& vertex : plane.vertices) {
			CHECK(vertex.normal.y == doctest::Approx(1.0f));
			CHECK(vertex.position.y == 0.0f);
			CHECK(vertex.uv.x <= 2.0f);
		}
		CHECK(plane.bounds.max.x == doctest::Approx(5.0f));
		checkTangentFrame(plane, "plane");
	}

	TEST_CASE("küre ve kapsül sınırları") {
		const MeshData sphere = Primitives::sphere(0.5f, 16, 8);
		checkCommon(sphere, "sphere");
		CHECK(sphere.bounds.max.y == doctest::Approx(0.5f));
		CHECK(sphere.bounds.min.y == doctest::Approx(-0.5f));
		for (const Vertex& vertex : sphere.vertices)
			CHECK(glm::dot(vertex.normal, glm::normalize(vertex.position)) > 0.999f);

		const MeshData capsule = Primitives::capsule(0.5f, 2.0f, 16, 4);
		checkCommon(capsule, "capsule");
		CHECK(capsule.bounds.max.y == doctest::Approx(1.0f));
		CHECK(capsule.bounds.min.y == doctest::Approx(-1.0f));
		CHECK(capsule.bounds.max.x == doctest::Approx(0.5f).epsilon(1e-3));
	}

	TEST_CASE("düz normaller: köşeler ayrılır, her köşe üçgeninin normalini alır") {
		MeshData mesh = Primitives::cube();
		mesh.generateFlatNormals();
		CHECK(mesh.vertices.size() == 36);
		for (uint32_t i = 0; i < mesh.indices.size(); ++i)
			CHECK(mesh.indices[i] == i);
		checkCommon(mesh, "flat cube");
	}

	TEST_CASE("AABB dönüşümü dönen kutuyu sarar") {
		AABB box{ glm::vec3(-1.0f), glm::vec3(1.0f) };
		const glm::mat4 matrix = glm::rotate(glm::translate(glm::mat4(1.0f), { 5.0f, 0.0f, 0.0f }), glm::radians(45.0f), { 0.0f, 1.0f, 0.0f });
		const AABB rotated = box.transformed(matrix);
		CHECK(rotated.getCenter().x == doctest::Approx(5.0f));
		CHECK(rotated.getExtents().x == doctest::Approx(std::sqrt(2.0f)));
		CHECK(rotated.getExtents().y == doctest::Approx(1.0f));
		CHECK_FALSE(AABB{}.isValid());
		CHECK_FALSE(AABB{}.transformed(matrix).isValid());
	}
}
