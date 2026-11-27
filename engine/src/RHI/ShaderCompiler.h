#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst::RHI {

	// Shader'ın hangi backend için derleneceği.
	enum class ShaderTarget : uint8_t {
		SPIRV,	// Vulkan (Faz 4)
		GLSL,	// OpenGL: SPIR-V -> SPIRV-Cross -> GLSL 4.60
		DXIL	// D3D12 (Faz 11)
	};

	struct UniformBufferReflection {
		std::string name;
		uint32_t set = 0;
		uint32_t binding = 0;
		uint32_t size = 0;
		ShaderStage stages = ShaderStage::None;
	};

	struct VertexInputReflection {
		std::string name;
		uint32_t location = 0;
	};

	// Shader'ın kullandığı kaynaklar (SPIR-V'den çıkarılır). Pipeline doğrulaması, ileride (Faz 4) Vulkan'ın
	// pipeline layout'u ve (Faz 6) materyal parametrelerinin editörde gösterilmesi için kullanılır.
	struct ShaderReflection {
		uint32_t pushConstantSize = 0;
		std::vector<UniformBufferReflection> uniformBuffers;
		std::vector<VertexInputReflection> vertexInputs;
	};

	struct CompiledShaderStage {
		ShaderStage stage = ShaderStage::None;
		std::string entryPoint;
		std::vector<uint32_t> spirv;
		std::string glsl;	// yalnızca ShaderTarget::GLSL
	};

	struct CompiledShader {
		std::vector<CompiledShaderStage> stages;
		ShaderReflection reflection;
	};

	struct ShaderCompileResult {
		bool success = false;
		CompiledShader shader;
		std::string errors;
		uint32_t stagesFromCache = 0;
	};

	// OpenGL'in tek düz binding uzayına, SPIR-V'nin (set, binding) çiftlerinin eşlenmesi.
	namespace GLSLBindings {
		// Push constant'lar GL'de bir uniform buffer'a dönüşür ve bu binding'i kullanır.
		constexpr uint32_t PushConstants = 0;
		constexpr uint32_t MaxSets = 4;
		constexpr uint32_t MaxBindingsPerSet = 8;
		constexpr uint32_t uniformBuffer(uint32_t set, uint32_t binding) { return 1 + set * MaxBindingsPerSet + binding; }
	}

	// HLSL -> (DXC) -> SPIR-V -> (SPIRV-Cross) -> hedef. DXC çalışma zamanında yüklenir (dxcompiler.dll);
	// bulunamazsa derleme hata döner, program çökmez.
	//
	// Uniform buffer düzeni D3D12 cbuffer kurallarıyla aynıdır (-fvk-use-dx-layout): C++ tarafındaki struct'lar
	// üç backend'de de aynı kalır. Kural: 16 baytlık sınırı aşan alanlar yeni 16 baytlık satıra geçer.
	class CATALYST_API ShaderCompiler {
	public:
		ShaderCompiler();
		~ShaderCompiler();
		ShaderCompiler(const ShaderCompiler&) = delete;
		ShaderCompiler& operator=(const ShaderCompiler&) = delete;

		bool isAvailable() const;

		// SPIR-V önbelleği (kaynak + giriş noktası + derleyici sürümü + argümanlar -> SPIR-V). Boş yol = kapalı.
		// TODO(Faz 6): #include edilen dosyalar anahtara dahil değil; dosya izleyici ile bağımlılık takibi gelecek.
		void setCacheDirectory(const std::filesystem::path& directory) { m_cacheDirectory = directory; }

		// sourcePath gerçek dosya yolu olmalı (sanal yol değil); #include'lar onun klasörüne göre çözülür.
		ShaderCompileResult compile(const std::filesystem::path& sourcePath, const ShaderDesc& desc, ShaderTarget target);
	private:
		struct Impl;
		std::unique_ptr<Impl> m_impl;
		std::filesystem::path m_cacheDirectory;
	};
}
