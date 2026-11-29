#include <doctest/doctest.h>
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Mathf.h"
#include "Catalyst/Math/Matrix4.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Math/Vector3.h"
#include "Math/MathInterop.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <format>

using namespace Catalyst;

// Kullanıcıya açık matematik tipleri (roadmap 5.0): davranışları motorun içindeki GLM hesaplarıyla aynı olmalı.

namespace {
	bool nearVec(const Vector3& a, const Vector3& b, float epsilon = 1.0e-4f) {
		return std::abs(a.x - b.x) <= epsilon && std::abs(a.y - b.y) <= epsilon && std::abs(a.z - b.z) <= epsilon;
	}
	bool sameRotation(const Quaternion& a, const Quaternion& b, float epsilon = 1.0e-4f) {
		return std::abs(std::abs(Quaternion::dot(a, b)) - 1.0f) < epsilon;
	}
	bool nearMat(const glm::mat4& a, const glm::mat4& b, float epsilon = 1.0e-4f) {
		for (int c = 0; c < 4; ++c)
			for (int r = 0; r < 4; ++r)
				if (std::abs(a[c][r] - b[c][r]) > epsilon)
					return false;
		return true;
	}
}

TEST_SUITE("Math") {
	TEST_CASE("Vector3: işlemler ve sabitler") {
		static_assert(Vector3::up + Vector3::right * 2.0f == Vector3(2.0f, 1.0f, 0.0f));
		static_assert(Vector3::dot(Vector3::up, Vector3::right) == 0.0f);
		static_assert(Vector3::cross(Vector3::right, Vector3::up) == Vector3::back);	// sağ el: X x Y = +Z
		CHECK(Vector3::forward == Vector3(0.0f, 0.0f, -1.0f));
		CHECK(Vector3(3.0f, 4.0f, 0.0f).length() == doctest::Approx(5.0f));
		CHECK(nearVec(Vector3(3.0f, 4.0f, 0.0f).normalized(), { 0.6f, 0.8f, 0.0f }));
		CHECK(Vector3::zero.normalized() == Vector3::zero);
		CHECK(Vector3::distance({ 1, 1, 1 }, { 1, 1, 4 }) == doctest::Approx(3.0f));
		CHECK(Vector3::angle(Vector3::up, Vector3::right) == doctest::Approx(90.0f));
		CHECK(Vector3::lerp(Vector3::zero, Vector3(10.0f), 2.0f) == Vector3(10.0f));	// t sıkıştırılır
		CHECK(Vector3::lerpUnclamped(Vector3::zero, Vector3(10.0f), 2.0f) == Vector3(20.0f));
		CHECK(Vector3::moveTowards(Vector3::zero, { 10.0f, 0.0f, 0.0f }, 3.0f) == Vector3(3.0f, 0.0f, 0.0f));
		CHECK(Vector3::moveTowards(Vector3::zero, { 1.0f, 0.0f, 0.0f }, 3.0f) == Vector3(1.0f, 0.0f, 0.0f));
		CHECK(nearVec(Vector3::reflect({ 1.0f, -1.0f, 0.0f }, Vector3::up), { 1.0f, 1.0f, 0.0f }));
		CHECK(nearVec(Vector3::projectOnPlane({ 1.0f, 2.0f, 3.0f }, Vector3::up), { 1.0f, 0.0f, 3.0f }));
		CHECK(Vector3::clampLength({ 10.0f, 0.0f, 0.0f }, 2.0f).length() == doctest::Approx(2.0f));
		CHECK((Vector3::min)({ 1, 5, 3 }, { 2, 4, 3 }) == Vector3(1, 4, 3));
	}

	TEST_CASE("Quaternion: GLM ile aynı dönüşler") {
		const Quaternion yaw = Quaternion::angleAxis(90.0f, Vector3::up);
		CHECK(nearVec(yaw * Vector3::forward, Vector3::left));
		CHECK(sameRotation(yaw, fromGlm(glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0)))));

		// Birleştirme: önce sağdaki
		const Quaternion pitch = Quaternion::angleAxis(90.0f, Vector3::right);
		CHECK(nearVec((yaw * pitch) * Vector3::forward, Vector3::up));
		CHECK(sameRotation(yaw * pitch, fromGlm(toGlm(yaw) * toGlm(pitch))));

		// Euler: z, x, y sırası; getEulerAngles tersi
		const Quaternion euler = Quaternion::euler(20.0f, -35.0f, 50.0f);
		CHECK(nearVec(euler.getEulerAngles(), { 20.0f, -35.0f, 50.0f }, 1.0e-2f));
		CHECK(sameRotation(euler, Quaternion::angleAxis(-35.0f, Vector3::up) * Quaternion::angleAxis(20.0f, Vector3::right)
			* Quaternion::angleAxis(50.0f, Vector3::forward * -1.0f)));

		CHECK(sameRotation(Quaternion::inverse(yaw) * yaw, Quaternion::identity));
		CHECK(Quaternion::angle(Quaternion::identity, yaw) == doctest::Approx(90.0f).epsilon(1e-3));
		CHECK(sameRotation(Quaternion::slerp(Quaternion::identity, yaw, 0.5f), Quaternion::angleAxis(45.0f, Vector3::up)));
		CHECK(Quaternion::angle(Quaternion::rotateTowards(Quaternion::identity, yaw, 30.0f), Quaternion::identity) == doctest::Approx(30.0f).epsilon(1e-3));
		CHECK(sameRotation(Quaternion::rotateTowards(Quaternion::identity, yaw, 120.0f), yaw));

		CHECK(nearVec(Quaternion::lookRotation({ 1.0f, 0.0f, 0.0f }) * Vector3::forward, Vector3::right));
		CHECK(nearVec(Quaternion::lookRotation(Vector3::up) * Vector3::forward, Vector3::up));	// up'a paralel
		CHECK(nearVec(Quaternion::fromToRotation(Vector3::up, Vector3::right) * Vector3::up, Vector3::right));
		CHECK(nearVec(Quaternion::fromToRotation(Vector3::up, Vector3::down) * Vector3::up, Vector3::down));	// ters yönler
		CHECK(Quaternion::angleAxis(45.0f, Vector3::zero) == Quaternion::identity);
	}

	TEST_CASE("Matrix4: GLM ile aynı") {
		const Vector3 position(1.0f, -2.0f, 3.0f), scale(1.0f, 2.0f, 3.0f);
		const Quaternion rotation = Quaternion::euler(10.0f, 20.0f, 30.0f);
		const Matrix4 trs = Matrix4::trs(position, rotation, scale);
		const glm::mat4 expected = glm::translate(glm::mat4(1.0f), toGlm(position)) * glm::mat4_cast(toGlm(rotation)) * glm::scale(glm::mat4(1.0f), toGlm(scale));
		CHECK(nearMat(toGlm(trs), expected));
		CHECK(nearMat(toGlm(Matrix4::translate(position) * Matrix4::rotate(rotation) * Matrix4::scale(scale)), expected));
		CHECK(nearMat(toGlm(trs * trs.inverse()), glm::mat4(1.0f)));
		CHECK(nearVec(trs.multiplyPoint(Vector3::zero), position));
		CHECK(nearVec(trs.multiplyVector(Vector3::zero), Vector3::zero));
		CHECK(trs.determinant() == doctest::Approx(6.0f).epsilon(1e-4));
		CHECK(Matrix4::identity == Matrix4{});
		CHECK(trs.getPosition() == position);
	}

	TEST_CASE("Color: sRGB, hex, HSV") {
		CHECK(Color::fromHex(0xFF8000) == Color(1.0f, 128.0f / 255.0f, 0.0f));
		CHECK(Color::fromBytes(255, 0, 0, 255) == Color::red);
		const Color linear = Color(0.5f, 0.0f, 1.0f, 0.25f).toLinear();
		CHECK(linear.r == doctest::Approx(0.2140f).epsilon(1e-3));
		CHECK(linear.g == 0.0f);
		CHECK(linear.b == doctest::Approx(1.0f));
		CHECK(linear.a == 0.25f);	// alfa çevrilmez
		const Color green = Color::fromHSV(120.0f, 1.0f, 1.0f);
		CHECK(green.r == doctest::Approx(0.0f));
		CHECK(green.g == doctest::Approx(1.0f));
		CHECK(green.b == doctest::Approx(0.0f));
		CHECK(Color::fromHSV(-240.0f, 1.0f, 1.0f).g == doctest::Approx(1.0f));	// ton başa sarar
		CHECK(Color::lerp(Color::black, Color::white, 0.5f) == Color(0.5f, 0.5f, 0.5f));
		CHECK(Color::white.withAlpha(0.5f).a == 0.5f);
	}

	TEST_CASE("Mathf") {
		static_assert(Mathf::clamp(5.0f, 0.0f, 1.0f) == 1.0f);
		static_assert(Mathf::lerp(0.0f, 10.0f, 0.25f) == 2.5f);
		static_assert(Mathf::moveTowards(0.0f, 10.0f, 3.0f) == 3.0f);
		CHECK(Mathf::inverseLerp(10.0f, 20.0f, 15.0f) == doctest::Approx(0.5f));
		CHECK(Mathf::repeat(370.0f, 360.0f) == doctest::Approx(10.0f));
		CHECK(Mathf::repeat(-10.0f, 360.0f) == doctest::Approx(350.0f));
		CHECK(Mathf::pingPong(3.0f, 2.0f) == doctest::Approx(1.0f));
		CHECK(Mathf::deltaAngle(350.0f, 10.0f) == doctest::Approx(20.0f));
		CHECK(Mathf::deltaAngle(10.0f, 350.0f) == doctest::Approx(-20.0f));
		CHECK(Mathf::smoothStep(0.0f, 1.0f, 0.5f) == doctest::Approx(0.5f));
		CHECK(Mathf::approximately(0.1f + 0.2f, 0.3f));
		CHECK(Mathf::sin(Mathf::PI * 0.5f) == doctest::Approx(1.0f));	// radyan
		CHECK(90.0f * Mathf::Deg2Rad == doctest::Approx(Mathf::PI * 0.5f));
	}

	TEST_CASE("std::format / Debug::log ile yazılabilir") {
		CHECK(std::format("{}", Vector3(1.0f, 2.5f, -3.0f)) == "(1, 2.5, -3)");
		CHECK(std::format("{:.2f}", Vector3(1.0f, 2.5f, -3.0f)) == "(1.00, 2.50, -3.00)");
		CHECK(std::format("{}", Vector2(1.0f, 2.0f)) == "(1, 2)");
		CHECK(std::format("{:.1f}", Color::red) == "(1.0, 0.0, 0.0, 1.0)");
		CHECK(std::format("{}", Quaternion::identity) == "(0, 0, 0, 1)");
	}
}
