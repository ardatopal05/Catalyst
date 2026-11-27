#include <doctest/doctest.h>
#include "RHI/ShaderCompiler.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace Catalyst::RHI;

// Matris düzeni regresyon testi. HLSL'in column_major matrisleri SPIR-V'de RowMajor olarak işaretlenir ve
// mul(M, v), v * M'ye çevrilir. GLSL'de bu ya `layout(row_major)` + `v * M` ya da transpoze + `M * v` olmalı;
// ikisi birden değil. SPIRV-Cross'un push constant -> uniform buffer yolunda ikisini birden yapan hatası
// (third_party/README.md'deki yama) bu testle yakalanır.
TEST_SUITE("ShaderCompiler") {
	TEST_CASE("push constant ve uniform buffer'daki matrisler GLSL'de aynı şekilde ele alınır") {
		ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());

		const auto directory = std::filesystem::temp_directory_path() / "catalyst-matrix-tests";
		std::filesystem::create_directories(directory);
		const auto path = directory / "Matrix.hlsl";
		std::ofstream(path, std::ios::binary) << R"(
cbuffer Camera : register(b0, space0) { float4x4 u_ViewProjection; };
struct ObjectData { float4x4 model; };
[[vk::push_constant]] ConstantBuffer<ObjectData> u_Object;
float4 VSMain(float3 p : POSITION) : SV_Position { return mul(u_ViewProjection, mul(u_Object.model, float4(p, 1.0))); }
float4 PSMain() : SV_Target { return 1.0; }
)";

		const ShaderCompileResult result = compiler.compile(path, {}, ShaderTarget::GLSL);
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
		INFO(result.errors);
		REQUIRE(result.success);

		const std::string& glsl = result.shader.stages[0].glsl;
		INFO(glsl);
		// İki matris de row_major olarak bildirilir...
		CHECK(glsl.find("layout(row_major) mat4 u_ViewProjection") != std::string::npos);
		CHECK(glsl.find("layout(row_major) mat4 model") != std::string::npos);
		// ...ve ikisi de vektörün sağından çarpılır (v * M). Hatalı durumda push constant matrisi soldan çarpılıyordu.
		CHECK(glsl.find("u_Object.model * ") == std::string::npos);
		CHECK(glsl.find("u_Object.model)") != std::string::npos);
	}
}
