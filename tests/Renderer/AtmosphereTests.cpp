#include <doctest/doctest.h>
#include "Renderer/Atmosphere.h"
#include "RHI/ShaderCompiler.h"

#include <filesystem>
#include <string>

using namespace Catalyst;

namespace {
	glm::vec3 sunAt(float elevationDegrees) {
		const float elevation = glm::radians(elevationDegrees);
		return { std::cos(elevation), std::sin(elevation), 0.0f };
	}

	void checkCompiles(const char* file, const char* computeEntry, const char* fragmentEntry = "PSMain") {
		RHI::ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		RHI::ShaderDesc desc;
		desc.path = file;
		if (computeEntry)
			desc.computeEntry = computeEntry;
		else
			desc.fragmentEntry = fragmentEntry;
		const std::filesystem::path path = std::filesystem::path(CATALYST_TEST_REPO_DIR) / "engine/assets/shaders" / file;
		for (const RHI::ShaderTarget target : { RHI::ShaderTarget::SPIRV, RHI::ShaderTarget::GLSL }) {
			const RHI::ShaderCompileResult result = compiler.compile(path, desc, target);
			const std::string context = std::string(file) + " " + (computeEntry ? computeEntry : fragmentEntry) + ": " + result.errors;
			INFO(context);
			CHECK(result.success);
		}
	}
}

TEST_SUITE("Atmosphere") {
	TEST_CASE("Öğlen güneşin ışığının çoğu yere ulaşır") {
		const glm::vec3 t = Atmosphere::transmittance(AtmosphereParams::earth(), 0.0f, sunAt(90.0f));
		CHECK(t.r > 0.85f);
		CHECK(t.g > 0.8f);
		CHECK(t.b > 0.7f);
		CHECK(t.r <= 1.0f);
		// Mavi en çok saçılır.
		CHECK(t.b < t.g);
		CHECK(t.g < t.r);
	}

	TEST_CASE("Gün batımında güneşin ışığı kızarır ve azalır") {
		const AtmosphereParams atmosphere = AtmosphereParams::earth();
		const glm::vec3 noon = Atmosphere::transmittance(atmosphere, 0.0f, sunAt(60.0f));
		const glm::vec3 sunset = Atmosphere::transmittance(atmosphere, 0.0f, sunAt(2.0f));
		CHECK(sunset.r < noon.r);
		CHECK(sunset.r / sunset.b > 3.0f * noon.r / noon.b);
		CHECK(sunset.r > sunset.g);
		CHECK(sunset.g > sunset.b);
	}

	TEST_CASE("Ufkun altındaki güneşin ışığı ulaşmaz") {
		const glm::vec3 t = Atmosphere::transmittance(AtmosphereParams::earth(), 0.0f, sunAt(-5.0f));
		CHECK(t.r == 0.0f);
		CHECK(t.g == 0.0f);
		CHECK(t.b == 0.0f);
	}

	TEST_CASE("Pus ışığı azaltır, yükseklik artırır") {
		const glm::vec3 clear = Atmosphere::transmittance(AtmosphereParams::earth(0.0f), 0.0f, sunAt(30.0f));
		const glm::vec3 normal = Atmosphere::transmittance(AtmosphereParams::earth(1.0f), 0.0f, sunAt(30.0f));
		const glm::vec3 hazy = Atmosphere::transmittance(AtmosphereParams::earth(5.0f), 0.0f, sunAt(30.0f));
		CHECK(clear.g > normal.g);
		CHECK(normal.g > hazy.g);
		const glm::vec3 mountain = Atmosphere::transmittance(AtmosphereParams::earth(), 3.0f, sunAt(30.0f));
		CHECK(mountain.g > normal.g);
		const glm::vec3 space = Atmosphere::transmittance(AtmosphereParams::earth(), 200.0f, sunAt(30.0f));
		CHECK(space.g == doctest::Approx(1.0f));
	}

	TEST_CASE("Sahnenin yüksekliği ve güneş diskinin katı açısı") {
		CHECK(Atmosphere::altitudeKm(1500.0f) == doctest::Approx(1.5f));
		CHECK(Atmosphere::altitudeKm(-20.0f) == 0.0f);
		// 0.53 derecelik güneş: yaklaşık 6.8e-5 steradyan.
		CHECK(Atmosphere::sunSolidAngle(0.53f) == doctest::Approx(6.72e-5f).epsilon(0.02));
	}

	TEST_CASE("Gökyüzü shader'ları derlenir") {
		for (const char* entry : { "TransmittanceMain", "MultiScatteringMain", "SkyViewMain", "SkyCaptureMain", "SkyCaptureTextureMain" })
			checkCompiles("Atmosphere.hlsl", entry);
		for (const char* entry : { "SpecularFilterMain", "DiffuseSHMain" })
			checkCompiles("EnvironmentLighting.hlsl", entry);
		checkCompiles("Sky.hlsl", nullptr, "PSAtmosphere");
		checkCompiles("Sky.hlsl", nullptr, "PSTexture");
		checkCompiles("Lit.hlsl", nullptr);
	}
}
