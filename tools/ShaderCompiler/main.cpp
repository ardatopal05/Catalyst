// CatalystShaderCompiler: motorun kendi shader zincirini (HLSL -> DXC -> SPIR-V -> SPIRV-Cross) komut satırından çalıştırır.
// Kullanım alanları: shader hatalarını motoru açmadan görmek, üretilen GLSL/SPIR-V'yi incelemek, CI'da shader'ları
// doğrulamak ve (Faz 12) asset cooking.
//
//   CatalystShaderCompiler <dosya.hlsl> [--target glsl|spirv] [--vs VSMain] [--ps PSMain] [--out <klasör>] [--quiet]
//
// Çıkış kodu: 0 başarılı, 1 derleme hatası, 2 kullanım hatası.

#include "RHI/ShaderCompiler.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#ifdef _WIN32
	#define WIN32_LEAN_AND_MEAN
	#define NOMINMAX
	#include <windows.h>
#endif

using namespace Catalyst::RHI;

namespace {
	void printUsage() {
		std::fputs(
			"Kullanım: CatalystShaderCompiler <dosya.hlsl> [seçenekler]\n"
			"  --target glsl|spirv   çıktı hedefi (varsayılan: glsl)\n"
			"  --vs <isim>           vertex shader giriş noktası (varsayılan: VSMain)\n"
			"  --ps <isim>           pixel shader giriş noktası (varsayılan: PSMain)\n"
			"  --out <klasör>        çıktıları yaz (<ad>.vs.glsl / <ad>.vs.spv ...); verilmezse yalnızca doğrular\n"
			"  --quiet               yalnızca hataları yaz\n", stderr);
	}

	const char* stageSuffix(ShaderStage stage) {
		return stage == ShaderStage::Vertex ? "vs" : "ps";
	}
}

int main(int argc, char** argv) {
#ifdef _WIN32
	SetConsoleOutputCP(CP_UTF8);
#endif
	if (argc < 2) {
		printUsage();
		return 2;
	}

	std::filesystem::path input;
	std::filesystem::path outputDirectory;
	ShaderTarget target = ShaderTarget::GLSL;
	ShaderDesc desc;
	bool quiet = false;

	for (int i = 1; i < argc; ++i) {
		const std::string_view argument = argv[i];
		const bool hasValue = i + 1 < argc;
		if (argument == "--target" && hasValue) {
			const std::string_view value = argv[++i];
			if (value == "glsl") target = ShaderTarget::GLSL;
			else if (value == "spirv") target = ShaderTarget::SPIRV;
			else { std::fprintf(stderr, "Bilinmeyen hedef: %s\n", argv[i]); return 2; }
		}
		else if (argument == "--vs" && hasValue) desc.vertexEntry = argv[++i];
		else if (argument == "--ps" && hasValue) desc.fragmentEntry = argv[++i];
		else if (argument == "--out" && hasValue) outputDirectory = argv[++i];
		else if (argument == "--quiet") quiet = true;
		else if (argument == "--help" || argument == "-h") { printUsage(); return 0; }
		else if (!argument.starts_with("--") && input.empty()) input = argument;
		else { std::fprintf(stderr, "Bilinmeyen argüman: %s\n", argv[i]); printUsage(); return 2; }
	}
	if (input.empty()) {
		printUsage();
		return 2;
	}

	ShaderCompiler compiler;
	if (!compiler.isAvailable()) {
		std::fputs("DXC yüklenemedi (dxcompiler.dll bu exe'nin yanında olmalı).\n", stderr);
		return 1;
	}

	const ShaderCompileResult result = compiler.compile(input, desc, target);
	if (!result.success) {
		std::fprintf(stderr, "%s: derleme başarısız\n%s\n", input.string().c_str(), result.errors.c_str());
		return 1;
	}

	if (!quiet) {
		const ShaderReflection& reflection = result.shader.reflection;
		std::printf("%s: OK (%s)\n", input.string().c_str(), target == ShaderTarget::GLSL ? "GLSL" : "SPIR-V");
		std::printf("  push constant: %u bayt\n", reflection.pushConstantSize);
		for (const UniformBufferReflection& ubo : reflection.uniformBuffers)
			std::printf("  uniform buffer '%s': space%u, b%u, %u bayt, aşamalar: %s%s\n", ubo.name.c_str(), ubo.set, ubo.binding, ubo.size,
				(static_cast<uint32_t>(ubo.stages) & static_cast<uint32_t>(ShaderStage::Vertex)) ? "VS " : "",
				(static_cast<uint32_t>(ubo.stages) & static_cast<uint32_t>(ShaderStage::Fragment)) ? "PS" : "");
		for (const ResourceReflection& texture : reflection.textures)
			std::printf("  texture '%s': space%u, t%u\n", texture.name.c_str(), texture.set, texture.binding);
		for (const ResourceReflection& sampler : reflection.samplers)
			std::printf("  sampler '%s': space%u, s%u\n", sampler.name.c_str(), sampler.set, sampler.binding);
		for (const VertexInputReflection& vertexInput : reflection.vertexInputs)
			std::printf("  vertex girdisi %u: %s\n", vertexInput.location, vertexInput.name.c_str());
		for (const GLSLSamplerBinding& binding : result.shader.glslSamplers) {
			if (binding.hasSampler)
				std::printf("  GL birim %u <- sampler space%u, s%u\n", binding.textureUnit, binding.samplerSet, binding.samplerBinding);
			else
				std::printf("  GL birim %u (sampler'sız okuma)\n", binding.textureUnit);
		}
	}

	if (!outputDirectory.empty()) {
		std::error_code ec;
		std::filesystem::create_directories(outputDirectory, ec);
		const std::string baseName = input.stem().string();
		for (const CompiledShaderStage& stage : result.shader.stages) {
			if (target == ShaderTarget::GLSL) {
				const auto path = outputDirectory / (baseName + "." + stageSuffix(stage.stage) + ".glsl");
				std::ofstream(path, std::ios::binary) << stage.glsl;
				if (!quiet) std::printf("  -> %s\n", path.string().c_str());
			}
			else {
				const auto path = outputDirectory / (baseName + "." + stageSuffix(stage.stage) + ".spv");
				std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(stage.spirv.data()),
					static_cast<std::streamsize>(stage.spirv.size() * sizeof(uint32_t)));
				if (!quiet) std::printf("  -> %s\n", path.string().c_str());
			}
		}
	}
	return 0;
}
