#include <doctest/doctest.h>
#include "Asset/MaterialFile.h"
#include "Renderer/GpuMaterial.h"
#include "RHI/ShaderCompiler.h"

#include <filesystem>
#include <fstream>

using namespace Catalyst;

namespace {
	RHI::ShaderReflection compile(const std::filesystem::path& path) {
		RHI::ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		const RHI::ShaderCompileResult result = compiler.compile(path, {}, RHI::ShaderTarget::GLSL);
		INFO(result.errors);
		REQUIRE(result.success);
		return result.shader.reflection;
	}
}

TEST_SUITE("Material") {
	TEST_CASE("Lit shader'ın materyal arayüzü reflection'dan çıkar") {
		const MaterialLayout layout = MaterialLayout::fromReflection(compile(std::filesystem::path(CATALYST_TEST_REPO_DIR) / "engine/assets/shaders/Lit.hlsl"));
		const MaterialParameterInfo* baseColor = layout.findParameter("BaseColor");
		REQUIRE(baseColor != nullptr);
		CHECK(baseColor->type == MaterialParameterType::Color4);
		CHECK(baseColor->defaultValue == Vector4(1.0f, 1.0f, 1.0f, 1.0f));
		CHECK(layout.findParameter("EmissiveColor")->defaultValue == Vector4(0.0f, 0.0f, 0.0f, 1.0f));
		CHECK(layout.findParameter("Metallic")->type == MaterialParameterType::Float);
		CHECK(layout.findParameter("Metallic")->defaultValue.x == doctest::Approx(0.0f));
		CHECK(layout.findParameter("Roughness")->defaultValue.x == doctest::Approx(0.5f));
		CHECK(layout.findParameter("OcclusionStrength")->defaultValue.x == doctest::Approx(1.0f));
		CHECK(layout.findParameter("EmissiveIntensity")->defaultValue.x == doctest::Approx(1.0f));
		CHECK(layout.findParameter("Specular") == nullptr);
		CHECK(layout.findParameter("Tiling")->type == MaterialParameterType::Float2);
		CHECK(layout.findParameter("Tiling")->defaultValue == Vector4(1.0f, 1.0f, 0.0f, 0.0f));
		CHECK(layout.findParameter("Flags") == nullptr);	// motora ayrılmış
		CHECK(layout.flagsOffset >= 0);
		REQUIRE(layout.textures.size() == 5);
		CHECK(layout.textures[0].name == "AlbedoMap");
		CHECK(layout.findTexture("NormalMap")->normalMap);
		CHECK(layout.findTexture("MetallicRoughnessMap") != nullptr);
		CHECK_FALSE(layout.findTexture("OcclusionMap")->normalMap);
		CHECK(layout.samplerBindings.size() == 1);
	}

	TEST_CASE("shader'a eklenen parametre materyalde kendiliğinden görünür") {
		const std::filesystem::path directory = std::filesystem::temp_directory_path() / "catalyst-material-tests";
		std::filesystem::create_directories(directory);
		const std::filesystem::path path = directory / "Glow.hlsl";
		std::ofstream(path, std::ios::binary) << R"(
cbuffer Material : register(b0, space1) {
	float4 u_BaseColor;
	float4 u_RimColor;
	float3 u_WindDirection;
	float u_Glow;
};
Texture2D u_AlbedoMap : register(t0, space1);
SamplerState u_Sampler : register(s0, space1);
struct VSOutput { float4 position : SV_Position; float2 uv : TEXCOORD0; };
VSOutput VSMain(float3 position : POSITION) { VSOutput o; o.position = float4(position, 1); o.uv = 0; return o; }
float4 PSMain(VSOutput input) : SV_Target {
	return u_AlbedoMap.Sample(u_Sampler, input.uv) * u_BaseColor + u_RimColor * u_Glow + float4(u_WindDirection, 0);
}
)";
		const MaterialLayout layout = MaterialLayout::fromReflection(compile(path));
		REQUIRE(layout.findParameter("Glow") != nullptr);
		CHECK(layout.findParameter("Glow")->type == MaterialParameterType::Float);
		CHECK(layout.findParameter("RimColor")->type == MaterialParameterType::Color4);
		CHECK(layout.findParameter("WindDirection")->type == MaterialParameterType::Float3);
		CHECK(layout.flagsOffset == -1);
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	TEST_CASE(".cmat okuma/yazma") {
		MaterialDefinition definition;
		definition.parameters["BaseColor"] = Vector4(0.5f, 0.25f, 1.0f, 1.0f);
		definition.parameters["Roughness"] = Vector4(0.3f, 0.0f, 0.0f, 0.0f);
		definition.textures["AlbedoMap"] = UUID(0xABCDEF0123456789ull);
		definition.alphaMode = AlphaMode::Mask;
		definition.doubleSided = true;
		const std::string text = MaterialFile::serialize(definition);

		MaterialDefinition loaded;
		std::string error;
		REQUIRE_MESSAGE(MaterialFile::parse(text, loaded, &error), error);
		CHECK(loaded == definition);

		// Kısa yazımlar: skaler, [r, g, b] (alfa 1)
		MaterialDefinition shorthand;
		REQUIRE(MaterialFile::parse("formatVersion: 2\nparameters:\n  Roughness: 0.7\n  Tint: [1, 0.5, 0]\n", shorthand));
		CHECK(shorthand.parameters.at("Roughness").x == doctest::Approx(0.7f));
		CHECK(shorthand.parameters.at("Tint") == Vector4(1.0f, 0.5f, 0.0f, 1.0f));
		CHECK(shorthand.shader == BuiltinAssets::LitShader);
		CHECK_FALSE(MaterialFile::parse("[ bozuk", shorthand, &error));
	}

	TEST_CASE("Sürüm 1 (Blinn-Phong) materyali pürüzlülüğe çevrilerek açılır") {
		MaterialDefinition matte;
		REQUIRE(MaterialFile::parse("formatVersion: 1\nparameters:\n  Specular: 0.06\n  Shininess: 8\n  BaseColor: [1, 0, 0, 1]\n", matte));
		CHECK_FALSE(matte.parameters.contains("Specular"));
		CHECK_FALSE(matte.parameters.contains("Shininess"));
		CHECK_FALSE(matte.parameters.contains("Metallic"));	// metal değil (varsayılan 0)
		const float matteRoughness = matte.parameters.at("Roughness").x;
		CHECK(matteRoughness > 0.6f);
		CHECK(matte.parameters.at("BaseColor") == Vector4(1.0f, 0.0f, 0.0f, 1.0f));

		// Güçlü ve keskin parlama: daha pürüzsüz. Parlaması olmayan: tamamen mat.
		MaterialDefinition glossy, dull, defaults;
		REQUIRE(MaterialFile::parse("formatVersion: 1\nparameters:\n  Specular: 0.9\n  Shininess: 96\n", glossy));
		REQUIRE(MaterialFile::parse("formatVersion: 1\nparameters:\n  Specular: 0\n", dull));
		REQUIRE(MaterialFile::parse("formatVersion: 1\nparameters:\n  Shininess: 32\n", defaults));
		CHECK(glossy.parameters.at("Roughness").x < 0.45f);
		CHECK(glossy.parameters.at("Roughness").x < matteRoughness);
		CHECK(dull.parameters.at("Roughness").x == doctest::Approx(1.0f));
		CHECK(defaults.parameters.at("Roughness").x == doctest::Approx(MaterialFile::roughnessFromBlinnPhong(0.5f, 32.0f)));

		// Kullanıcının kendi Roughness'ı korunur; başka shader'ın parametrelerine dokunulmaz; sürüm 2 çevrilmez.
		MaterialDefinition explicitRoughness, custom, current;
		REQUIRE(MaterialFile::parse("formatVersion: 1\nparameters:\n  Specular: 0.9\n  Roughness: 0.25\n", explicitRoughness));
		CHECK(explicitRoughness.parameters.at("Roughness").x == doctest::Approx(0.25f));
		REQUIRE(MaterialFile::parse("formatVersion: 1\nshader: \"0123456789ABCDEF\"\nparameters:\n  Specular: 0.9\n", custom));
		CHECK(custom.parameters.contains("Specular"));
		REQUIRE(MaterialFile::parse("formatVersion: 2\nparameters:\n  Specular: 0.9\n", current));
		CHECK(current.parameters.contains("Specular"));

		// Yazılan dosya yeni sürümle.
		CHECK(MaterialFile::serialize(matte).find("formatVersion: 2") != std::string::npos);
	}
}
