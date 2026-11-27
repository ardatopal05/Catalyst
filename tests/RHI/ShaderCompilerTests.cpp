#include <doctest/doctest.h>
#include "RHI/ShaderCompiler.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace Catalyst::RHI;

// GPU gerektirmez: HLSL -> SPIR-V -> GLSL zincirini ve reflection'ı doğrular (dxcompiler.dll test exe'sinin yanında).
namespace {
	struct TempShader {
		std::filesystem::path directory;
		std::filesystem::path path;

		explicit TempShader(const std::string& source) {
			directory = std::filesystem::temp_directory_path() / "catalyst-shader-tests";
			std::filesystem::create_directories(directory);
			path = directory / "Test.hlsl";
			std::ofstream(path, std::ios::binary) << source;
		}
		~TempShader() {
			std::error_code ec;
			std::filesystem::remove_all(directory, ec);
		}
	};

	const char* ValidShader = R"(
cbuffer Camera : register(b0, space0) { float4x4 u_ViewProjection; };
cbuffer Material : register(b2, space1) { float4 u_Tint; float u_Roughness; };
struct ObjectData { float4x4 model; float4 color; };
[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;

struct VSInput { float3 position : POSITION; float2 uv : TEXCOORD0; };
struct VSOutput { float4 position : SV_Position; float2 uv : TEXCOORD0; };

VSOutput VSMain(VSInput input) {
	VSOutput o;
	o.position = mul(u_ViewProjection, mul(u_Object.model, float4(input.position, 1.0)));
	o.uv = input.uv;
	return o;
}
float4 PSMain(VSOutput input) : SV_Target { return u_Object.color * u_Tint * u_Roughness + float4(input.uv, 0, 0); }
)";
}

TEST_SUITE("ShaderCompiler") {
	TEST_CASE("DXC yüklenebiliyor") {
		ShaderCompiler compiler;
		CHECK(compiler.isAvailable());
	}

	TEST_CASE("HLSL, GLSL'e derlenir ve reflection çıkarılır") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(ValidShader);

		const ShaderCompileResult result = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		INFO(result.errors);
		REQUIRE(result.success);
		REQUIRE(result.shader.stages.size() == 2);

		const ShaderReflection& reflection = result.shader.reflection;
		CHECK(reflection.pushConstantSize == 80);	// float4x4 + float4

		REQUIRE(reflection.uniformBuffers.size() == 2);
		const auto findBuffer = [&](uint32_t set) -> const UniformBufferReflection* {
			for (const auto& ubo : reflection.uniformBuffers)
				if (ubo.set == set) return &ubo;
			return nullptr;
		};
		const UniformBufferReflection* camera = findBuffer(0);
		const UniformBufferReflection* material = findBuffer(1);
		REQUIRE(camera);
		REQUIRE(material);
		CHECK(camera->name == "Camera");
		CHECK(camera->binding == 0);
		CHECK(camera->size == 64);
		CHECK(static_cast<uint32_t>(camera->stages) == static_cast<uint32_t>(ShaderStage::Vertex));
		CHECK(material->name == "Material");
		CHECK(material->binding == 2);
		CHECK(material->size == 20);	// float4 + float (D3D12 cbuffer düzeni)
		CHECK(static_cast<uint32_t>(material->stages) == static_cast<uint32_t>(ShaderStage::Fragment));

		// Vertex girdileri: konum sırasıyla, HLSL semantiğiyle (VertexLayout eleman adlarıyla karşılaştırılabilir).
		REQUIRE(reflection.vertexInputs.size() == 2);
		CHECK(reflection.vertexInputs[0].location == 0);
		CHECK(reflection.vertexInputs[0].name == "POSITION");
		CHECK(reflection.vertexInputs[1].location == 1);
		CHECK(reflection.vertexInputs[1].name == "TEXCOORD0");

		// GL: (set, binding) düz binding uzayına eşlenmiş, push constant'lar uniform buffer'a dönüşmüş olmalı.
		const std::string& vertexGLSL = result.shader.stages[0].glsl;
		const std::string& fragmentGLSL = result.shader.stages[1].glsl;
		CHECK(vertexGLSL.find("#version 460") != std::string::npos);
		CHECK(vertexGLSL.find("binding = " + std::to_string(GLSLBindings::uniformBuffer(0, 0))) != std::string::npos);
		CHECK(fragmentGLSL.find("binding = " + std::to_string(GLSLBindings::uniformBuffer(1, 2))) != std::string::npos);
		CHECK(vertexGLSL.find("binding = " + std::to_string(GLSLBindings::PushConstants)) != std::string::npos);
		CHECK(vertexGLSL.find("push_constant") == std::string::npos);
	}

	TEST_CASE("derleme hatası çökmez, hata mesajı döner") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader("float4 VSMain() : SV_Position { return 1.0 } float4 PSMain() : SV_Target { return 0; }");

		const ShaderCompileResult result = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		CHECK_FALSE(result.success);
		CHECK_FALSE(result.errors.empty());
	}

	TEST_CASE("olmayan dosya ve giriş noktası hata olarak döner") {
		ShaderCompiler compiler;
		CHECK_FALSE(compiler.compile("yok/Yok.hlsl", {}, ShaderTarget::GLSL).success);

		TempShader shader(ValidShader);
		ShaderDesc desc;
		desc.vertexEntry = "Olmayan";
		CHECK_FALSE(compiler.compile(shader.path, desc, ShaderTarget::GLSL).success);
	}

	TEST_CASE("önbellek: ikinci derleme diskten gelir, sonuç aynıdır") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(ValidShader);
		compiler.setCacheDirectory(shader.directory / "cache");

		const ShaderCompileResult first = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		const ShaderCompileResult second = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		REQUIRE(first.success);
		REQUIRE(second.success);
		CHECK(first.stagesFromCache == 0);
		CHECK(second.stagesFromCache == 2);
		CHECK(first.shader.stages[0].spirv == second.shader.stages[0].spirv);
		CHECK(first.shader.stages[1].glsl == second.shader.stages[1].glsl);
	}

	TEST_CASE("push constant 128 baytı aşarsa reddedilir") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(R"(
struct Big { float4x4 a; float4x4 b; float4 c; };
[[vk::push_constant]] ConstantBuffer<Big> u_Big;
float4 VSMain(float3 p : POSITION) : SV_Position { return mul(u_Big.a, float4(p, 1)) + u_Big.c; }
float4 PSMain() : SV_Target { return u_Big.b[0]; }
)");
		const ShaderCompileResult result = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		CHECK_FALSE(result.success);
		CHECK(result.errors.find("128") != std::string::npos);
	}
}
