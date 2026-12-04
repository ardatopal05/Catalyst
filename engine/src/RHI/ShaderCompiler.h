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

	// Uniform buffer üyesinin tipi (materyal parametreleri için; roadmap 6.4).
	enum class ShaderValueType : uint8_t {
		Unknown,	// dizi, struct, matris dışı karmaşık tipler: materyal parametresi olamaz
		Float, Float2, Float3, Float4,
		Int, Int2, Int3, Int4,
		UInt, UInt2, UInt3, UInt4,
		Float4x4,
	};

	struct UniformMemberReflection {
		std::string name;		// HLSL'deki isim ("u_BaseColor")
		ShaderValueType type = ShaderValueType::Unknown;
		uint32_t offset = 0;	// bayt, D3D12 cbuffer kuralları
		uint32_t size = 0;
	};

	struct UniformBufferReflection {
		std::string name;
		uint32_t set = 0;
		uint32_t binding = 0;
		uint32_t size = 0;
		ShaderStage stages = ShaderStage::None;
		std::vector<UniformMemberReflection> members;
	};

	// Texture (tN), sampler (sN), StructuredBuffer (tN) ve okunup yazılan kaynak (uN) bağlamaları. binding, HLSL'deki
	// register numarasıdır.
	struct ResourceReflection {
		std::string name;
		uint32_t set = 0;
		uint32_t binding = 0;
		ShaderStage stages = ShaderStage::None;
		TextureDimension dimension = TextureDimension::Texture2D;	// texture'larda
		Format format = Format::Unknown;	// RWTexture'larda: [[vk::image_format("...")]] ile verilen format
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
		std::vector<ResourceReflection> textures;
		std::vector<ResourceReflection> samplers;
		std::vector<VertexInputReflection> vertexInputs;
		std::vector<ResourceReflection> structuredBuffers;	// tN: StructuredBuffer / ByteAddressBuffer
		std::vector<ResourceReflection> storageBuffers;		// uN: RWStructuredBuffer / RWByteAddressBuffer
		std::vector<ResourceReflection> storageTextures;	// uN: RWTexture*
		uint32_t threadGroupSize[3] = { 0, 0, 0 };			// compute: [numthreads(x, y, z)]
	};

	// OpenGL: HLSL'de ayrı olan texture ve sampler, GLSL'de birleşik `sampler2D` olur. Texture kendi birimine
	// (GLSLBindings::texture) bağlanır; o birime hangi sampler nesnesinin bağlanacağını bu tablo söyler.
	// Kısıt: GL'de bir texture bir shader içinde yalnızca tek bir sampler ile örneklenebilir.
	struct GLSLSamplerBinding {
		uint32_t textureUnit = 0;
		bool hasSampler = true;		// false: texture sampler'sız okunuyor (Texture2D.Load)
		uint32_t samplerSet = 0;
		uint32_t samplerBinding = 0;
	};

	// OpenGL'de okunup yazılan kaynakların bağlama noktaları (set'ten bağımsız, register'a göre): StructuredBuffer tN ->
	// SSBO N, RWStructuredBuffer uN -> SSBO 8 + N, RWTexture uN -> image birimi N. Bir shader'da aynı register numarası
	// iki set'te kullanılamaz (derleyici hata verir). Çizimde/dispatch'te bu tabloya göre bağlanır.
	struct GLSLStorageBinding {
		enum class Kind : uint8_t { StructuredBuffer, StorageBuffer, StorageTexture };
		Kind kind = Kind::StructuredBuffer;
		uint32_t set = 0;
		uint32_t binding = 0;	// HLSL register
		uint32_t glBinding = 0;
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
		std::vector<GLSLSamplerBinding> glslSamplers;	// yalnızca ShaderTarget::GLSL
		std::vector<GLSLStorageBinding> glslStorage;	// yalnızca ShaderTarget::GLSL
	};

	struct ShaderCompileResult {
		bool success = false;
		CompiledShader shader;
		std::string errors;
		uint32_t stagesFromCache = 0;
		// #include edilen dosyalar (çözülmüş gerçek yollar; başarısız derlemede de dolu olabilir: hata bir include'daysa
		// o dosya düzeltilince yeniden denenir).
		std::vector<std::filesystem::path> dependencies;
	};

	// SPIR-V'de bir set içindeki bütün kaynaklar tek binding uzayını paylaşır (Vulkan descriptor set layout'u).
	// HLSL'de ise b0, t0 ve s0 ayrı register'lardır. Çakışmasınlar diye DXC her register tipini kaydırır:
	// SPIR-V binding = kaydırma + register numarası.
	namespace SpirvBindingShift {
		constexpr uint32_t UniformBuffer = 0;
		constexpr uint32_t Texture = 16;
		constexpr uint32_t Sampler = 32;
		constexpr uint32_t Storage = 48;
		static_assert(MaxUniformBuffersPerSet <= Texture && Texture + MaxTexturesPerSet <= Sampler && Sampler + MaxSamplersPerSet <= Storage);
	}

	// OpenGL'in tip başına tek düz binding uzayına, (set, register) çiftlerinin eşlenmesi.
	namespace GLSLBindings {
		// Push constant'lar GL'de bir uniform buffer'a dönüşür ve bu binding'i kullanır.
		constexpr uint32_t PushConstants = 0;
		constexpr uint32_t uniformBuffer(uint32_t set, uint32_t binding) { return 1 + set * MaxUniformBuffersPerSet + binding; }
		// Texture birimi (glBindTextureUnit). GL 4.6 en az 80 birim garanti eder; biz 64'ünü kullanırız.
		constexpr uint32_t texture(uint32_t set, uint32_t binding) { return set * MaxTexturesPerSet + binding; }
		constexpr uint32_t MaxTextureUnits = MaxResourceSets * MaxTexturesPerSet;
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

		// SPIR-V önbelleği (kaynak + giriş noktası + tanımlar + derleyici sürümü + argümanlar -> SPIR-V). Her kaydın
		// yanında #include ettiği dosyaların içerik özetleri tutulur; biri değişmişse kayıt kullanılmaz. Boş yol = kapalı.
		void setCacheDirectory(const std::filesystem::path& directory) { m_cacheDirectory = directory; }
		// #include "..." aramasına eklenen klasör (önce shader'ın kendi klasörüne bakılır). Motorun ortak shader
		// dosyaları için engine://shaders.
		void addIncludeDirectory(const std::filesystem::path& directory);

		// sourcePath gerçek dosya yolu olmalı (sanal yol değil); #include'lar onun klasörüne göre çözülür.
		ShaderCompileResult compile(const std::filesystem::path& sourcePath, const ShaderDesc& desc, ShaderTarget target);
	private:
		struct Impl;
		std::unique_ptr<Impl> m_impl;
		std::filesystem::path m_cacheDirectory;
		std::vector<std::filesystem::path> m_includeDirectories;
	};
}
