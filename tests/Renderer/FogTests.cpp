#include <doctest/doctest.h>
#include "Renderer/FogRenderer.h"
#include "RHI/ShaderCompiler.h"

#include <cmath>
#include <filesystem>
#include <string>

using namespace Catalyst;

namespace {
	// Optik derinliğin sayısal integrali (karşılaştırma için).
	double numericOpticalDepth(float density, float height, float falloff, float y0, float v, float t0, float t1) {
		constexpr int Steps = 200000;
		const double dt = (static_cast<double>(t1) - t0) / Steps;
		double sum = 0.0;
		for (int i = 0; i < Steps; ++i) {
			const double t = t0 + (i + 0.5) * dt;
			sum += FogRenderer::densityAt(density, height, falloff, static_cast<float>(y0 + v * t)) * dt;
		}
		return sum;
	}
}

TEST_SUITE("Sis") {
	TEST_CASE("hacmin dilimleri yakında sık, uzakta seyrek; derinlik ve dilim birbirinin tersi") {
		constexpr float Distance = FogRenderer::VolumeDistance;
		CHECK(FogRenderer::sliceCoordinate(0.0f, Distance) == doctest::Approx(0.0f));
		CHECK(FogRenderer::sliceCoordinate(Distance, Distance) == doctest::Approx(1.0f));
		for (const float depth : { 0.5f, 3.0f, 17.0f, 64.0f }) {
			const float coordinate = FogRenderer::sliceCoordinate(depth, Distance);
			CHECK(FogRenderer::sliceDepth(coordinate, Distance) == doctest::Approx(depth).epsilon(1e-4));
		}
		// İlk dilim son dilimden çok daha ince.
		const float n = static_cast<float>(FogRenderer::SliceCount);
		const float first = FogRenderer::sliceDepth(1.0f / n, Distance);
		const float last = Distance - FogRenderer::sliceDepth((n - 1.0f) / n, Distance);
		CHECK(first < 0.25f);
		CHECK(last > 10.0f * first);
	}

	TEST_CASE("yükseklik sisinin analitik optik derinliği sayısal integrale eşit") {
		struct Ray { float y0, v, t0, t1; };
		const Ray rays[] = {
			{ 1.5f, 0.0f, 0.0f, 200.0f },		// yatay, sisin üstünde
			{ -2.0f, 0.0f, 10.0f, 50.0f },		// yatay, sisin içinde
			{ -5.0f, 0.3f, 0.0f, 120.0f },		// aşağıdan yukarı, sis yüksekliğini geçer
			{ 30.0f, -0.4f, 5.0f, 150.0f },	// yukarıdan aşağı
			{ 12.0f, 0.02f, 0.0f, 400.0f },	// neredeyse yatay
			{ 8.0f, 0.95f, 0.0f, 60.0f },		// dik yukarı
		};
		for (const Ray& ray : rays) {
			const float analytic = FogRenderer::heightFogOpticalDepth(0.02f, 0.0f, 15.0f, ray.y0, ray.v, ray.t0, ray.t1);
			const double numeric = numericOpticalDepth(0.02f, 0.0f, 15.0f, ray.y0, ray.v, ray.t0, ray.t1);
			INFO("y0 " << ray.y0 << ", v " << ray.v);
			CHECK(analytic == doctest::Approx(numeric).epsilon(2e-3));
		}
		// Boş aralık ve gökyüzüne doğru (sonsuza yakın) ışın sonlu.
		CHECK(FogRenderer::heightFogOpticalDepth(0.02f, 0.0f, 15.0f, 1.0f, 0.5f, 10.0f, 10.0f) == 0.0f);
		const float sky = FogRenderer::heightFogOpticalDepth(0.02f, 0.0f, 15.0f, 1.0f, 0.5f, 0.0f, 1.0e7f);
		CHECK(std::isfinite(sky));
		CHECK(sky == doctest::Approx(0.02f * std::exp(-1.0f / 15.0f) * 15.0f / 0.5f).epsilon(1e-3));
	}

	TEST_CASE("zamansal yumuşatmanın kayması hücrenin içinde ve frame'den frame'e değişir") {
		for (uint32_t frame = 0; frame < 32; ++frame) {
			const glm::vec3 jitter = FogRenderer::jitter(frame);
			for (int i = 0; i < 3; ++i) {
				CHECK(jitter[i] > -0.5f);
				CHECK(jitter[i] < 0.5f);
			}
			CHECK(jitter != FogRenderer::jitter(frame + 1));
		}
	}

	TEST_CASE("sis shader'ları derlenir") {
		RHI::ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		const std::filesystem::path shaders = std::filesystem::path(CATALYST_TEST_REPO_DIR) / "engine/assets/shaders";
		struct Entry { const char* file; const char* vertex; const char* fragment; const char* compute; };
		const Entry entries[] = {
			{ "Fog.hlsl", nullptr, nullptr, "ScatteringMain" },
			{ "Fog.hlsl", nullptr, nullptr, "IntegrateMain" },
			{ "Fog.hlsl", "VSMain", "PSApply", nullptr },
			{ "AerialPerspective.hlsl", nullptr, nullptr, "AerialPerspectiveMain" },
			{ "Lit.hlsl", "VSMain", "PSMain", nullptr },
			{ "Sky.hlsl", "VSMain", "PSAtmosphere", nullptr },
			{ "DebugView.hlsl", "VSMain", "PSVolume", nullptr },
		};
		for (const Entry& entry : entries) {
			RHI::ShaderDesc desc;
			desc.path = entry.file;
			if (entry.compute) {
				desc.computeEntry = entry.compute;
			}
			else {
				desc.vertexEntry = entry.vertex;
				desc.fragmentEntry = entry.fragment;
			}
			for (const RHI::ShaderTarget target : { RHI::ShaderTarget::SPIRV, RHI::ShaderTarget::GLSL }) {
				const RHI::ShaderCompileResult result = compiler.compile(shaders / entry.file, desc, target);
				const std::string context = std::string(entry.file) + " " + (entry.compute ? entry.compute : entry.fragment) + ": " + result.errors;
				INFO(context);
				CHECK(result.success);
			}
		}
	}
}
