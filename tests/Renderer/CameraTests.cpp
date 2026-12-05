#include <doctest/doctest.h>
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"
#include "Renderer/RenderView.h"

#include <glm/gtc/epsilon.hpp>

#include <cmath>

using namespace Catalyst;

namespace {
	glm::vec3 toNdc(const glm::mat4& matrix, const glm::vec3& point) {
		const glm::vec4 clip = matrix * glm::vec4(point, 1.0f);
		return glm::vec3(clip) / clip.w;
	}
	glm::mat4 projectionOf(const Camera& camera, float aspect) {
		return toGlm(camera.getProjectionMatrix(aspect));
	}
}

TEST_SUITE("Camera") {
	TEST_CASE("perspektif: sağ el, -Z ileri, derinlik yakında 0 uzakta 1") {
		Camera camera;
		camera.nearClip = 0.5f;
		camera.farClip = 100.0f;
		camera.fieldOfView = 60.0f;
		const glm::mat4 projection = projectionOf(camera, 16.0f / 9.0f);

		CHECK(toNdc(projection, { 0.0f, 0.0f, -0.5f }).z == doctest::Approx(0.0f).epsilon(1e-5));
		CHECK(toNdc(projection, { 0.0f, 0.0f, -100.0f }).z == doctest::Approx(1.0f).epsilon(1e-5));
		const float middle = toNdc(projection, { 0.0f, 0.0f, -10.0f }).z;
		CHECK(middle > 0.0f);
		CHECK(middle < 1.0f);

		// Y yukarı, X sağ; dikey FOV: d uzaklıkta tan(fov/2)*d yüksekliği NDC'de 1'e düşer.
		const float distance = 5.0f;
		const float halfHeight = std::tan(glm::radians(30.0f)) * distance;
		CHECK(toNdc(projection, { 0.0f, halfHeight, -distance }).y == doctest::Approx(1.0f).epsilon(1e-4));
		CHECK(toNdc(projection, { halfHeight * 16.0f / 9.0f, 0.0f, -distance }).x == doctest::Approx(1.0f).epsilon(1e-4));
	}

	TEST_CASE("ortografik: orthographicSize görünen yüksekliğin yarısıdır") {
		Camera camera;
		camera.projection = ProjectionType::Orthographic;
		camera.orthographicSize = 5.0f;
		camera.nearClip = 1.0f;
		camera.farClip = 11.0f;
		const glm::mat4 projection = projectionOf(camera, 2.0f);
		const glm::vec3 corner = toNdc(projection, { 10.0f, 5.0f, -1.0f });
		CHECK(corner.x == doctest::Approx(1.0f));
		CHECK(corner.y == doctest::Approx(1.0f));
		CHECK(corner.z == doctest::Approx(0.0f));
		CHECK(toNdc(projection, { 0.0f, 0.0f, -11.0f }).z == doctest::Approx(1.0f));
	}

	TEST_CASE("view matrisi kameranın dünya matrisinin tersidir; ölçek yok sayılır") {
		Transform transform;
		transform.position = { 1.0f, 2.0f, 3.0f };
		transform.setEulerAngles({ 10.0f, 40.0f, 0.0f });
		const glm::mat4 view = makeViewMatrix(toGlm(transform.position), toGlm(transform.rotation));
		const glm::mat4 identity = view * toGlm(transform.getWorldMatrix());
		for (int i = 0; i < 4; ++i)
			CHECK(glm::all(glm::epsilonEqual(identity[i], glm::mat4(1.0f)[i], 1.0e-4f)));

		// Kameranın önündeki nokta kamera uzayında -Z'de
		CHECK((view * glm::vec4(toGlm(transform.position + transform.forward() * 2.0f), 1.0f)).z == doctest::Approx(-2.0f));
	}

	TEST_CASE("geçersiz değerler kırpılır (NaN/sonsuz üretmez)") {
		Camera camera;
		camera.nearClip = 0.0f;
		camera.farClip = 0.0f;
		camera.fieldOfView = 0.0f;
		const glm::mat4 projection = projectionOf(camera, 0.0f);
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 4; ++j)
				CHECK(std::isfinite(projection[i][j]));
	}
	TEST_CASE("reverse-Z: GPU izdüşümü derinliği ters çevirir (yakın 1, uzak 0), x/y aynı kalır") {
		for (const ProjectionType type : { ProjectionType::Perspective, ProjectionType::Orthographic }) {
			Camera camera;
			camera.projection = type;
			camera.nearClip = 0.5f;
			camera.farClip = 200.0f;
			const float aspect = 16.0f / 9.0f;
			const glm::mat4 standard = projectionOf(camera, aspect);
			const glm::mat4 reversed = makeReverseZProjection(camera, aspect);
			const glm::vec3 nearPoint = toNdc(reversed, { 0.3f, -0.2f, -0.5f });
			const glm::vec3 farPoint = toNdc(reversed, { 30.0f, 12.0f, -200.0f });
			CHECK(nearPoint.z == doctest::Approx(1.0f).epsilon(1e-4));
			CHECK(farPoint.z == doctest::Approx(0.0f).epsilon(1e-4));
			// Ara noktada iki matrisin derinlikleri toplamı 1 (d_ters = 1 - d), ekrandaki konum aynı.
			const glm::vec3 point{ 1.0f, 0.5f, -20.0f };
			const glm::vec3 a = toNdc(standard, point), b = toNdc(reversed, point);
			CHECK(a.x == doctest::Approx(b.x).epsilon(1e-4));
			CHECK(a.y == doctest::Approx(b.y).epsilon(1e-4));
			CHECK(a.z + b.z == doctest::Approx(1.0f).epsilon(1e-4));
		}
	}

	TEST_CASE("RenderView: standart ve GPU izdüşümü, yakın/uzak düzlemler") {
		Camera camera;
		camera.nearClip = 0.0f;	// kırpılır
		camera.farClip = 50.0f;
		const RenderView view = RenderView::create(320, 180, camera, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
		CHECK(view.width == 320);
		CHECK(view.getAspectRatio() == doctest::Approx(320.0f / 180.0f));
		CHECK(view.nearPlane > 0.0f);
		CHECK(view.farPlane == doctest::Approx(50.0f));
		CHECK_FALSE(view.orthographic);
		CHECK_FALSE(view.output.isValid());	// swapchain
		CHECK(toNdc(view.getViewProjection(), { 0.0f, 0.0f, -50.0f }).z == doctest::Approx(1.0f).epsilon(1e-4));
		CHECK(toNdc(view.getGpuViewProjection(), { 0.0f, 0.0f, -50.0f }).z == doctest::Approx(0.0f).epsilon(1e-4));
	}
}
