#include <doctest/doctest.h>
#include "Math/Transform.h"

#include <glm/gtc/epsilon.hpp>

#include <cmath>

using namespace Catalyst;

namespace {
	bool nearVec(const glm::vec3& a, const glm::vec3& b, float epsilon = 1.0e-4f) {
		return glm::all(glm::epsilonEqual(a, b, epsilon));
	}
	bool nearMat(const glm::mat4& a, const glm::mat4& b, float epsilon = 1.0e-4f) {
		for (int i = 0; i < 4; ++i)
			if (!glm::all(glm::epsilonEqual(a[i], b[i], epsilon)))
				return false;
		return true;
	}
	// q ve -q aynı dönüşü temsil eder.
	bool sameRotation(const glm::quat& a, const glm::quat& b) {
		return std::abs(glm::dot(a, b)) > 0.9999f;
	}
}

TEST_SUITE("Transform") {
	TEST_CASE("varsayılan transform birim matristir") {
		CHECK(nearMat(Transform{}.toMatrix(), glm::mat4(1.0f)));
	}

	TEST_CASE("TRS sırası: önce ölçek, sonra dönüş, sonra öteleme") {
		Transform transform;
		transform.position = { 1.0f, 2.0f, 3.0f };
		transform.setEulerDegrees({ 0.0f, 90.0f, 0.0f });
		transform.scale = glm::vec3(2.0f);
		// (1,0,0) -> ölçek (2,0,0) -> Y etrafında +90° (sağ el) (0,0,-2) -> öteleme (1,2,1)
		CHECK(nearVec(glm::vec3(transform.toMatrix() * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)), { 1.0f, 2.0f, 1.0f }));
	}

	TEST_CASE("yön vektörleri: -Z ileri, +X sağ, +Y yukarı") {
		Transform transform;
		CHECK(nearVec(transform.forward(), { 0.0f, 0.0f, -1.0f }));
		CHECK(nearVec(transform.right(), { 1.0f, 0.0f, 0.0f }));
		CHECK(nearVec(transform.up(), { 0.0f, 1.0f, 0.0f }));
		transform.setEulerDegrees({ 0.0f, 90.0f, 0.0f });	// pozitif yaw sola döndürür
		CHECK(nearVec(transform.forward(), { -1.0f, 0.0f, 0.0f }));
		transform.setEulerDegrees({ 90.0f, 0.0f, 0.0f });	// pozitif pitch yukarı baktırır
		CHECK(nearVec(transform.forward(), { 0.0f, 1.0f, 0.0f }));
	}

	TEST_CASE("Euler açıları geri okunur") {
		const glm::vec3 cases[] = { { 30.0f, 45.0f, 10.0f }, { -60.0f, 170.0f, -20.0f }, { 0.0f, -90.0f, 0.0f }, { 85.0f, 10.0f, 5.0f } };
		for (const glm::vec3& angles : cases) {
			Transform transform;
			transform.setEulerDegrees(angles);
			CAPTURE(angles.x);
			CAPTURE(angles.y);
			CAPTURE(angles.z);
			CHECK(nearVec(transform.getEulerDegrees(), angles, 1.0e-2f));
		}
		// Gimbal lock'ta da aynı dönüş elde edilir (açılar farklı olabilir).
		Transform locked;
		locked.setEulerDegrees({ 90.0f, 30.0f, 20.0f });
		Transform again;
		again.setEulerDegrees(locked.getEulerDegrees());
		CHECK(sameRotation(locked.rotation, again.rotation));
	}

	TEST_CASE("lookAt -Z eksenini hedefe çevirir ve yatay kalır") {
		Transform transform;
		transform.position = { 0.0f, 0.0f, 5.0f };
		transform.lookAt({ 0.0f, 0.0f, 0.0f });
		CHECK(nearVec(transform.forward(), { 0.0f, 0.0f, -1.0f }));

		transform.position = { 1.0f, 2.0f, 3.0f };
		transform.lookAt({ 4.0f, 6.0f, 3.0f });
		CHECK(nearVec(transform.forward(), glm::normalize(glm::vec3(3.0f, 4.0f, 0.0f))));
		CHECK(std::abs(transform.right().y) < 1.0e-4f);	// roll yok
		CHECK(transform.up().y > 0.0f);

		// Hedef tam yukarıdaysa da geçerli bir dönüş üretilir.
		transform.position = {};
		transform.lookAt({ 0.0f, 10.0f, 0.0f });
		CHECK(nearVec(transform.forward(), { 0.0f, 1.0f, 0.0f }));
	}

	TEST_CASE("fromMatrix TRS'yi geri verir (ayna dahil)") {
		Transform transform;
		transform.position = { 1.0f, -2.0f, 3.0f };
		transform.setEulerDegrees({ 20.0f, -35.0f, 50.0f });
		transform.scale = { 1.0f, 2.0f, 3.0f };
		const Transform decomposed = Transform::fromMatrix(transform.toMatrix());
		CHECK(nearVec(decomposed.position, transform.position));
		CHECK(nearVec(decomposed.scale, transform.scale));
		CHECK(sameRotation(decomposed.rotation, transform.rotation));

		transform.scale = { -1.0f, 2.0f, 1.0f };
		CHECK(nearMat(Transform::fromMatrix(transform.toMatrix()).toMatrix(), transform.toMatrix()));
	}
}
