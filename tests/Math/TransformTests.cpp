#include <doctest/doctest.h>
#include "Catalyst/Scene/Transform.h"

#include <cmath>

using namespace Catalyst;

// Sahneye ait olmayan (tek başına) Transform: dünya değerleri yerel değerlerle aynı. Hiyerarşi testleri: Scene/HierarchyTests.

namespace {
	bool nearVec(const Vector3& a, const Vector3& b, float epsilon = 1.0e-4f) {
		return std::abs(a.x - b.x) <= epsilon && std::abs(a.y - b.y) <= epsilon && std::abs(a.z - b.z) <= epsilon;
	}
	bool nearMat(const Matrix4& a, const Matrix4& b, float epsilon = 1.0e-4f) {
		for (int c = 0; c < 4; ++c)
			for (int r = 0; r < 4; ++r)
				if (std::abs(a[c][r] - b[c][r]) > epsilon)
					return false;
		return true;
	}
	// q ve -q aynı dönüşü temsil eder.
	bool sameRotation(const Quaternion& a, const Quaternion& b) {
		return std::abs(Quaternion::dot(a, b)) > 0.9999f;
	}
}

TEST_SUITE("Transform") {
	TEST_CASE("varsayılan transform birim matristir") {
		CHECK(nearMat(Transform{}.getLocalMatrix(), Matrix4::identity));
		CHECK(nearMat(Transform{}.getWorldMatrix(), Matrix4::identity));
	}

	TEST_CASE("TRS sırası: önce ölçek, sonra dönüş, sonra öteleme") {
		Transform transform;
		transform.position = { 1.0f, 2.0f, 3.0f };
		transform.setEulerAngles({ 0.0f, 90.0f, 0.0f });
		transform.scale = Vector3(2.0f);
		// (1,0,0) -> ölçek (2,0,0) -> Y etrafında +90° (sağ el) (0,0,-2) -> öteleme (1,2,1)
		CHECK(nearVec(transform.transformPoint({ 1.0f, 0.0f, 0.0f }), { 1.0f, 2.0f, 1.0f }));
		CHECK(nearVec(transform.inverseTransformPoint({ 1.0f, 2.0f, 1.0f }), { 1.0f, 0.0f, 0.0f }));
	}

	TEST_CASE("yön vektörleri: -Z ileri, +X sağ, +Y yukarı") {
		Transform transform;
		CHECK(nearVec(transform.forward(), Vector3::forward));
		CHECK(nearVec(transform.right(), Vector3::right));
		CHECK(nearVec(transform.up(), Vector3::up));
		transform.setEulerAngles({ 0.0f, 90.0f, 0.0f });	// pozitif yaw sola döndürür
		CHECK(nearVec(transform.forward(), Vector3::left));
		transform.setEulerAngles({ 90.0f, 0.0f, 0.0f });	// pozitif pitch yukarı baktırır
		CHECK(nearVec(transform.forward(), Vector3::up));
	}

	TEST_CASE("Euler açıları geri okunur") {
		const Vector3 cases[] = { { 30.0f, 45.0f, 10.0f }, { -60.0f, 170.0f, -20.0f }, { 0.0f, -90.0f, 0.0f }, { 85.0f, 10.0f, 5.0f } };
		for (const Vector3& angles : cases) {
			Transform transform;
			transform.setEulerAngles(angles);
			CAPTURE(angles.x);
			CAPTURE(angles.y);
			CAPTURE(angles.z);
			CHECK(nearVec(transform.getEulerAngles(), angles, 1.0e-2f));
		}
		// Gimbal lock'ta da aynı dönüş elde edilir (açılar farklı olabilir).
		Transform locked;
		locked.setEulerAngles({ 90.0f, 30.0f, 20.0f });
		Transform again;
		again.setEulerAngles(locked.getEulerAngles());
		CHECK(sameRotation(locked.rotation, again.rotation));
	}

	TEST_CASE("rotate ve translate: kendi eksenleri ve dünya eksenleri") {
		Transform transform;
		transform.rotate(Vector3::up, 90.0f);
		CHECK(nearVec(transform.forward(), Vector3::left));
		// Kendi eksenleri: ileri (artık -X) yönünde 2 birim
		transform.translate(Vector3::forward * 2.0f);
		CHECK(nearVec(transform.position, { -2.0f, 0.0f, 0.0f }));
		// Dünya eksenleri: dönüşten bağımsız
		transform.translate(Vector3::forward * 2.0f, Space::World);
		CHECK(nearVec(transform.position, { -2.0f, 0.0f, -2.0f }));

		// Self: önce yaw sonra kendi X'i etrafında pitch; World: dünyanın X'i etrafında.
		Transform self, world;
		self.rotate(Vector3::up, 90.0f);
		self.rotate(Vector3::right, 90.0f);
		CHECK(nearVec(self.forward(), Vector3::up));
		world.rotate(Vector3::up, 90.0f);
		world.rotate(Vector3::right, 90.0f, Space::World);
		CHECK(nearVec(world.forward(), Vector3::left));
		CHECK(nearVec(world.up(), Vector3::back));

		Transform euler;
		euler.rotate({ 0.0f, 90.0f, 0.0f });
		CHECK(nearVec(euler.forward(), Vector3::left));
	}

	TEST_CASE("lookAt ileri yönü hedefe çevirir ve yatay kalır") {
		Transform transform;
		transform.position = { 0.0f, 0.0f, 5.0f };
		transform.lookAt(Vector3::zero);
		CHECK(nearVec(transform.forward(), Vector3::forward));

		transform.position = { 1.0f, 2.0f, 3.0f };
		transform.lookAt({ 4.0f, 6.0f, 3.0f });
		CHECK(nearVec(transform.forward(), Vector3(3.0f, 4.0f, 0.0f).normalized()));
		CHECK(std::abs(transform.right().y) < 1.0e-4f);	// roll yok
		CHECK(transform.up().y > 0.0f);

		// Hedef tam yukarıdaysa da geçerli bir dönüş üretilir.
		transform.position = {};
		transform.lookAt({ 0.0f, 10.0f, 0.0f });
		CHECK(nearVec(transform.forward(), Vector3::up));
	}

	TEST_CASE("fromMatrix TRS'yi geri verir (ayna dahil)") {
		Transform transform;
		transform.position = { 1.0f, -2.0f, 3.0f };
		transform.setEulerAngles({ 20.0f, -35.0f, 50.0f });
		transform.scale = { 1.0f, 2.0f, 3.0f };
		const Transform decomposed = Transform::fromMatrix(transform.getLocalMatrix());
		CHECK(nearVec(decomposed.position, transform.position));
		CHECK(nearVec(decomposed.scale, transform.scale));
		CHECK(sameRotation(decomposed.rotation, transform.rotation));

		transform.scale = { -1.0f, 2.0f, 1.0f };
		CHECK(nearMat(Transform::fromMatrix(transform.getLocalMatrix()).getLocalMatrix(), transform.getLocalMatrix()));
	}
}
