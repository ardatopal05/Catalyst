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
		// Yanına başka bir dosya (ör. #include edilen) yazar.
		std::filesystem::path write(const std::string& name, const std::string& text) const {
			const std::filesystem::path file = directory / name;
			std::filesystem::create_directories(file.parent_path());
			std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
			return file;
		}
	};

	const ResourceReflection* findResource(const std::vector<ResourceReflection>& list, const char* name) {
		for (const ResourceReflection& resource : list)
			if (resource.name == name)
				return &resource;
		return nullptr;
	}

	const GLSLStorageBinding* findStorage(const CompiledShader& shader, GLSLStorageBinding::Kind kind, uint32_t binding) {
		for (const GLSLStorageBinding& storage : shader.glslStorage)
			if (storage.kind == kind && storage.binding == binding)
				return &storage;
		return nullptr;
	}

	const char* ComputeShader = R"(
struct Particle { float4 position; float4 velocity; };
StructuredBuffer<Particle> u_Input : register(t1, space0);
RWStructuredBuffer<Particle> u_Output : register(u0, space0);
RWStructuredBuffer<uint> u_Counter : register(u2, space1);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> u_Image : register(u1, space0);
[[vk::image_format("r32f")]] RWTexture3D<float> u_Volume : register(u3, space1);
[[vk::image_format("rgba8")]] RWTexture2DArray<float4> u_Layers : register(u4, space0);
Texture2DArray u_Shadows : register(t2, space1);
TextureCube u_Sky : register(t3, space1);
Texture3D u_Noise : register(t4, space1);
SamplerState u_Sampler : register(s0, space1);
struct Params { uint count; float scale; };
[[vk::push_constant]] ConstantBuffer<Params> u_Params;

[numthreads(64, 2, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
	if (id.x >= u_Params.count) return;
	Particle p = u_Input[id.x];
	float4 sampled = u_Shadows.SampleLevel(u_Sampler, float3(0.5, 0.5, 1), 0) + u_Sky.SampleLevel(u_Sampler, float3(1, 0, 0), 0)
		+ u_Noise.SampleLevel(u_Sampler, float3(0.5, 0.5, 0.5), 0);
	p.position += p.velocity * u_Params.scale + sampled;
	u_Output[id.x] = p;
	uint previous;
	InterlockedAdd(u_Counter[0], 1, previous);
	u_Image[id.xy] = p.position;
	u_Volume[uint3(id.x, 0, 0)] = p.position.x;
	u_Layers[uint3(id.xy, 2)] = p.velocity;
}
)";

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

	TEST_CASE("compute: thread grubu, okunup yazılan kaynaklar ve GL bağlama noktaları") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(ComputeShader);
		ShaderDesc desc;
		desc.computeEntry = "CSMain";
		REQUIRE(desc.isCompute());

		for (ShaderTarget target : { ShaderTarget::GLSL, ShaderTarget::SPIRV }) {
			const ShaderCompileResult result = compiler.compile(shader.path, desc, target);
			INFO(result.errors);
			REQUIRE(result.success);
			REQUIRE(result.shader.stages.size() == 1);
			CHECK(result.shader.stages[0].stage == ShaderStage::Compute);
			const ShaderReflection& reflection = result.shader.reflection;
			CHECK(reflection.threadGroupSize[0] == 64);
			CHECK(reflection.threadGroupSize[1] == 2);
			CHECK(reflection.threadGroupSize[2] == 1);
			CHECK(reflection.pushConstantSize == 8);

			// StructuredBuffer tN, RWStructuredBuffer uN ayrı listelerde; register numaraları HLSL'deki gibi.
			REQUIRE(reflection.structuredBuffers.size() == 1);
			CHECK(reflection.structuredBuffers[0].name == "u_Input");
			CHECK(reflection.structuredBuffers[0].binding == 1);
			CHECK(reflection.structuredBuffers[0].stages == ShaderStage::Compute);
			REQUIRE(reflection.storageBuffers.size() == 2);
			REQUIRE(findResource(reflection.storageBuffers, "u_Output"));
			CHECK(findResource(reflection.storageBuffers, "u_Output")->binding == 0);
			REQUIRE(findResource(reflection.storageBuffers, "u_Counter"));
			CHECK(findResource(reflection.storageBuffers, "u_Counter")->set == 1);
			CHECK(findResource(reflection.storageBuffers, "u_Counter")->binding == 2);

			// RWTexture'lar: şekil ve shader'da yazılan format.
			REQUIRE(reflection.storageTextures.size() == 3);
			const ResourceReflection* image = findResource(reflection.storageTextures, "u_Image");
			const ResourceReflection* volume = findResource(reflection.storageTextures, "u_Volume");
			const ResourceReflection* layers = findResource(reflection.storageTextures, "u_Layers");
			REQUIRE(image);
			REQUIRE(volume);
			REQUIRE(layers);
			CHECK(image->binding == 1);
			CHECK(image->format == Format::R16G16B16A16_Float);
			CHECK(image->dimension == TextureDimension::Texture2D);
			CHECK(volume->set == 1);
			CHECK(volume->format == Format::R32_Float);
			CHECK(volume->dimension == TextureDimension::Texture3D);
			CHECK(layers->format == Format::R8G8B8A8_UNorm);
			CHECK(layers->dimension == TextureDimension::Texture2DArray);

			// Örneklenen texture'ların şekli de yansıtılır (görünüm bildirime göre seçilir).
			REQUIRE(reflection.textures.size() == 3);
			CHECK(findResource(reflection.textures, "u_Shadows")->dimension == TextureDimension::Texture2DArray);
			CHECK(findResource(reflection.textures, "u_Sky")->dimension == TextureDimension::TextureCube);
			CHECK(findResource(reflection.textures, "u_Noise")->dimension == TextureDimension::Texture3D);

			if (target == ShaderTarget::GLSL) {
				// GL: StructuredBuffer tN -> SSBO N, RWStructuredBuffer uN -> SSBO 8 + N, RWTexture uN -> image birimi N.
				using Kind = GLSLStorageBinding::Kind;
				REQUIRE(result.shader.glslStorage.size() == 6);
				REQUIRE(findStorage(result.shader, Kind::StructuredBuffer, 1));
				CHECK(findStorage(result.shader, Kind::StructuredBuffer, 1)->glBinding == 1);
				REQUIRE(findStorage(result.shader, Kind::StorageBuffer, 0));
				CHECK(findStorage(result.shader, Kind::StorageBuffer, 0)->glBinding == MaxStructuredBuffersPerSet + 0);
				REQUIRE(findStorage(result.shader, Kind::StorageBuffer, 2));
				CHECK(findStorage(result.shader, Kind::StorageBuffer, 2)->glBinding == MaxStructuredBuffersPerSet + 2);
				CHECK(findStorage(result.shader, Kind::StorageBuffer, 2)->set == 1);
				REQUIRE(findStorage(result.shader, Kind::StorageTexture, 3));
				CHECK(findStorage(result.shader, Kind::StorageTexture, 3)->glBinding == 3);
				const std::string& glsl = result.shader.stages[0].glsl;
				CHECK(glsl.find("local_size_x = 64") != std::string::npos);
				CHECK(glsl.find("rgba16f") != std::string::npos);
				CHECK(glsl.find("sampler2DArray") != std::string::npos);
				CHECK(glsl.find("samplerCube") != std::string::npos);
				CHECK(glsl.find("sampler3D") != std::string::npos);
			}
			else {
				CHECK(result.shader.glslStorage.empty());
			}
		}
	}

	TEST_CASE("compute: hatalı kaynak bildirimleri reddedilir") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		ShaderDesc desc;
		desc.computeEntry = "CSMain";

		// Format yazılmazsa DXC eleman tipinden çıkarır (float4 -> rgba32f, float -> r32f); çıkaramadığında format yazılmalı
		// (GL'de zorunlu).
		TempShader inferred(R"(
RWTexture2D<float4> u_Color : register(u0);
RWTexture2D<float> u_Single : register(u1);
[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_Color[id.xy] = 1; u_Single[id.xy] = 2; }
)");
		const ShaderCompileResult implicitFormats = compiler.compile(inferred.path, desc, ShaderTarget::GLSL);
		INFO(implicitFormats.errors);
		REQUIRE(implicitFormats.success);
		REQUIRE(findResource(implicitFormats.shader.reflection.storageTextures, "u_Color"));
		CHECK(findResource(implicitFormats.shader.reflection.storageTextures, "u_Color")->format == Format::R32G32B32A32_Float);
		CHECK(findResource(implicitFormats.shader.reflection.storageTextures, "u_Single")->format == Format::R32_Float);

		TempShader noFormat(R"(
RWTexture2D<float3> u_Image : register(u0);
[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_Image[id.xy] = 1; }
)");
		const ShaderCompileResult formatless = compiler.compile(noFormat.path, desc, ShaderTarget::GLSL);
		CHECK_FALSE(formatless.success);
		CHECK(formatless.errors.find("image_format") != std::string::npos);

		// StructuredBuffer t0-t7 aralığında.
		TempShader highStructured(R"(
StructuredBuffer<float> u_Input : register(t9);
RWStructuredBuffer<float> u_Output : register(u0);
[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_Output[id.x] = u_Input[id.x]; }
)");
		const ShaderCompileResult structured = compiler.compile(highStructured.path, desc, ShaderTarget::GLSL);
		CHECK_FALSE(structured.success);
		CHECK(structured.errors.find("t9") != std::string::npos);

		// GL'de aynı u register'ı iki set'te kullanılamaz.
		TempShader clash(R"(
RWStructuredBuffer<float> u_A : register(u1, space0);
RWStructuredBuffer<float> u_B : register(u1, space2);
[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_A[id.x] = u_B[id.x]; }
)");
		const ShaderCompileResult clashing = compiler.compile(clash.path, desc, ShaderTarget::GLSL);
		CHECK_FALSE(clashing.success);
		CHECK(clashing.errors.find("çakışıyor") != std::string::npos);
		// Vulkan'da set'ler ayrı binding uzayları: sorun yok.
		CHECK(compiler.compile(clash.path, desc, ShaderTarget::SPIRV).success);
	}

	TEST_CASE("ön işlemci tanımları varyant üretir") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(R"(
#ifndef QUALITY
#define QUALITY 1
#endif
RWStructuredBuffer<uint> u_Output : register(u0);
[numthreads(QUALITY * 8, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_Output[id.x] = QUALITY; }
)");
		compiler.setCacheDirectory(shader.directory / "cache");
		ShaderDesc desc;
		desc.computeEntry = "CSMain";
		const ShaderCompileResult low = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		desc.defines = { "QUALITY=4" };
		const ShaderCompileResult high = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		INFO(low.errors, high.errors);
		REQUIRE(low.success);
		REQUIRE(high.success);
		CHECK(low.shader.reflection.threadGroupSize[0] == 8);
		CHECK(high.shader.reflection.threadGroupSize[0] == 32);	// tanımlar önbellek anahtarında: ayrı kayıt
		CHECK(high.stagesFromCache == 0);
		const ShaderCompileResult again = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		CHECK(again.stagesFromCache == 1);
		CHECK(again.shader.reflection.threadGroupSize[0] == 32);
	}

	TEST_CASE("#include: bağımlılıklar kaydedilir, include değişince önbellek kullanılmaz") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		TempShader shader(R"(
#include "Common/Value.hlsli"
#include "Shared.hlsli"
RWStructuredBuffer<uint> u_Output : register(u0);
[numthreads(1, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID) { u_Output[0] = VALUE + SHARED; }
)");
		const std::filesystem::path value = shader.write("Common/Value.hlsli", "#define VALUE 3\n");
		// Ek include klasöründen (motorda engine://shaders gibi).
		const std::filesystem::path shared = shader.write("extra/Shared.hlsli", "#define SHARED 10\n");
		compiler.addIncludeDirectory(shader.directory / "extra");
		compiler.setCacheDirectory(shader.directory / "cache");
		ShaderDesc desc;
		desc.computeEntry = "CSMain";

		const auto contains = [](const std::vector<std::filesystem::path>& files, const std::filesystem::path& file) {
			for (const std::filesystem::path& candidate : files)
				if (std::filesystem::equivalent(candidate, file))
					return true;
			return false;
		};
		const ShaderCompileResult first = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		INFO(first.errors);
		REQUIRE(first.success);
		CHECK(first.dependencies.size() == 2);
		CHECK(contains(first.dependencies, value));
		CHECK(contains(first.dependencies, shared));
		CHECK(first.shader.stages[0].glsl.find("13u") != std::string::npos);

		// Önbellekten gelen derleme de bağımlılıkları bilir (hot reload include değişikliğini görebilsin).
		const ShaderCompileResult cached = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		CHECK(cached.stagesFromCache == 1);
		CHECK(cached.dependencies.size() == 2);
		CHECK(contains(cached.dependencies, value));

		// Ana dosya aynı, include değişti: önbellek kaydı geçersiz.
		shader.write("Common/Value.hlsli", "#define VALUE 5\n");
		const ShaderCompileResult changed = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		INFO(changed.errors);
		REQUIRE(changed.success);
		CHECK(changed.stagesFromCache == 0);
		CHECK(changed.shader.stages[0].glsl.find("15u") != std::string::npos);

		// Hatalı include'da da bağımlılık bilinir: dosya düzeltilince yeniden denenir.
		shader.write("Common/Value.hlsli", "#define VALUE (5 +\n");
		const ShaderCompileResult broken = compiler.compile(shader.path, desc, ShaderTarget::GLSL);
		CHECK_FALSE(broken.success);
		CHECK(contains(broken.dependencies, value));
	}
}
