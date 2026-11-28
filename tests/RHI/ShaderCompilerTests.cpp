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

	TEST_CASE("texture ve sampler'lar: reflection ve GL birleşik sampler eşlemesi") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(R"(
cbuffer Material : register(b0, space1) { float4 u_Tint; };
Texture2D u_Albedo : register(t0, space1);
Texture2D u_Normal : register(t3, space1);
SamplerState u_Sampler : register(s1, space1);
Texture2D<float4> u_Lookup : register(t2, space0);
float4 VSMain(float3 p : POSITION) : SV_Position { return float4(p, 1); }
float4 PSMain(float4 position : SV_Position) : SV_Target {
	float4 c = u_Albedo.Sample(u_Sampler, position.xy) * u_Tint + u_Normal.Sample(u_Sampler, position.yx);
	c += u_Lookup.Load(int3(0, 0, 0));
	clip(c.a - 0.5);
	return c;
}
)");
		const ShaderCompileResult result = compiler.compile(shader.path, {}, ShaderTarget::GLSL);
		INFO(result.errors);
		REQUIRE(result.success);
		const ShaderReflection& reflection = result.shader.reflection;

		// b0 ve t0 aynı set'te çakışmaz (SPIR-V binding kaydırması); reflection HLSL register numaralarını verir.
		REQUIRE(reflection.uniformBuffers.size() == 1);
		CHECK(reflection.uniformBuffers[0].binding == 0);
		REQUIRE(reflection.textures.size() == 3);
		const auto findTexture = [&](const char* name) -> const ResourceReflection* {
			for (const auto& texture : reflection.textures)
				if (texture.name == name) return &texture;
			return nullptr;
		};
		REQUIRE(findTexture("u_Albedo"));
		CHECK(findTexture("u_Albedo")->set == 1);
		CHECK(findTexture("u_Albedo")->binding == 0);
		CHECK(findTexture("u_Normal")->binding == 3);
		CHECK(findTexture("u_Lookup")->set == 0);
		CHECK(findTexture("u_Lookup")->binding == 2);
		CHECK(static_cast<uint32_t>(findTexture("u_Albedo")->stages) == static_cast<uint32_t>(ShaderStage::Fragment));
		REQUIRE(reflection.samplers.size() == 1);
		CHECK(reflection.samplers[0].name == "u_Sampler");
		CHECK(reflection.samplers[0].set == 1);
		CHECK(reflection.samplers[0].binding == 1);

		// GL: her texture kendi birimine; sampler'ı o birime bağlanacak. Load ile okunan texture'ın sampler'ı yok.
		REQUIRE(result.shader.glslSamplers.size() == 3);
		const auto findUnit = [&](uint32_t unit) -> const GLSLSamplerBinding* {
			for (const auto& binding : result.shader.glslSamplers)
				if (binding.textureUnit == unit) return &binding;
			return nullptr;
		};
		const GLSLSamplerBinding* albedo = findUnit(GLSLBindings::texture(1, 0));
		REQUIRE(albedo);
		CHECK(albedo->hasSampler);
		CHECK(albedo->samplerSet == 1);
		CHECK(albedo->samplerBinding == 1);
		REQUIRE(findUnit(GLSLBindings::texture(1, 3)));
		REQUIRE(findUnit(GLSLBindings::texture(0, 2)));
		CHECK_FALSE(findUnit(GLSLBindings::texture(0, 2))->hasSampler);

		const std::string& glsl = result.shader.stages[1].glsl;
		CHECK(glsl.find("binding = " + std::to_string(GLSLBindings::texture(1, 0))) != std::string::npos);
		CHECK(glsl.find("binding = " + std::to_string(GLSLBindings::uniformBuffer(1, 0))) != std::string::npos);
		// clip(): GL'de discard (Vulkan 1.3 hedefinde demote olurdu ve SPIRV-Cross GL'e çeviremezdi)
		CHECK(glsl.find("discard") != std::string::npos);

		// Aynı shader Vulkan hedefi (SPIR-V, Vulkan 1.3) için de derlenir: clip() orada HLSL'e uygun demote olur.
		// Vulkan backend'i descriptor set layout'larını reflection'dan kurar: iki hedefte de aynı olmalı.
		const ShaderCompileResult vulkan = compiler.compile(shader.path, {}, ShaderTarget::SPIRV);
		INFO(vulkan.errors);
		REQUIRE(vulkan.success);
		const auto hasCapability = [](const std::vector<uint32_t>& spirv, uint32_t capability) {
			constexpr uint32_t OpCapability = (2u << 16) | 17u;	// kelime sayısı 2, opcode 17
			for (size_t i = 5; i + 1 < spirv.size(); ++i)
				if (spirv[i] == OpCapability && spirv[i + 1] == capability)
					return true;
			return false;
		};
		constexpr uint32_t DemoteToHelperInvocation = 5379;
		CHECK(hasCapability(vulkan.shader.stages[1].spirv, DemoteToHelperInvocation));
		CHECK_FALSE(hasCapability(result.shader.stages[1].spirv, DemoteToHelperInvocation));
		CHECK(vulkan.shader.glslSamplers.empty());
		CHECK(vulkan.shader.stages[1].glsl.empty());
		REQUIRE(vulkan.shader.reflection.textures.size() == result.shader.reflection.textures.size());
		for (size_t i = 0; i < result.shader.reflection.textures.size(); ++i) {
			CHECK(vulkan.shader.reflection.textures[i].set == result.shader.reflection.textures[i].set);
			CHECK(vulkan.shader.reflection.textures[i].binding == result.shader.reflection.textures[i].binding);
		}
		CHECK(vulkan.shader.reflection.samplers.size() == result.shader.reflection.samplers.size());
		CHECK(vulkan.shader.reflection.uniformBuffers.size() == result.shader.reflection.uniformBuffers.size());
	}

	TEST_CASE("GL: bir texture iki farklı sampler'la örneklenemez; register sınırı aşılamaz") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader twoSamplers(R"(
Texture2D u_Texture : register(t0);
SamplerState u_Linear : register(s0);
SamplerState u_Point : register(s1);
float4 VSMain(float3 p : POSITION) : SV_Position { return float4(p, 1); }
float4 PSMain(float4 position : SV_Position) : SV_Target { return u_Texture.Sample(u_Linear, position.xy) + u_Texture.Sample(u_Point, position.yx); }
)");
		const ShaderCompileResult conflict = compiler.compile(twoSamplers.path, {}, ShaderTarget::GLSL);
		CHECK_FALSE(conflict.success);
		CHECK(conflict.errors.find("sampler") != std::string::npos);

		TempShader outOfRange(R"(
Texture2D u_Texture : register(t20);
SamplerState u_Sampler : register(s0);
float4 VSMain(float3 p : POSITION) : SV_Position { return float4(p, 1); }
float4 PSMain(float4 position : SV_Position) : SV_Target { return u_Texture.Sample(u_Sampler, position.xy); }
)");
		const ShaderCompileResult range = compiler.compile(outOfRange.path, {}, ShaderTarget::GLSL);
		CHECK_FALSE(range.success);
		CHECK(range.errors.find("t20") != std::string::npos);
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
