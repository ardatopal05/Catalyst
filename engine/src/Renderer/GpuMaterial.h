#pragma once
#include "Core/Base.h"
#include "Asset/AssetTypes.h"
#include "Catalyst/Math/Vector4.h"
#include "RHI/RHITypes.h"

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	namespace RHI {
		class Device;
		struct ShaderReflection;
	}

	enum class AlphaMode : uint8_t { Opaque, Mask, Blend };
	CATALYST_API const char* alphaModeName(AlphaMode mode);
	CATALYST_API AlphaMode alphaModeFromString(std::string_view text);

	enum class MaterialParameterType : uint8_t { Float, Float2, Float3, Float4, Color3, Color4, Int, UInt };

	struct MaterialParameterInfo {
		std::string name;			// materyal dosyasında ve Inspector'da: "BaseColor"
		std::string uniformName;	// shader'da: "u_BaseColor"
		MaterialParameterType type = MaterialParameterType::Float;
		uint32_t offset = 0;
		Vector4 defaultValue;

		bool isColor() const { return type == MaterialParameterType::Color3 || type == MaterialParameterType::Color4; }
	};

	struct MaterialTextureInfo {
		std::string name;			// "AlbedoMap"
		std::string uniformName;	// "u_AlbedoMap"
		uint32_t binding = 0;
		bool normalMap = false;		// boşken düz normal (yoksa beyaz) bağlanır
	};

	// Bir shader'ın materyal arayüzü (HLSL space1): parametreler (cbuffer üyeleri), texture'lar ve sampler'lar. Elle
	// yazılmaz, shader reflection'dan çıkar (roadmap 6.4): shader'a bir parametre eklenince materyalde kendiliğinden belirir.
	//
	// Kurallar: parametre adları "u_" önekiyle yazılır; adında "Color" geçen float3/float4 renk sayılır (sRGB düzenlenir,
	// shader'a linear gider). "u_Flags" motora ayrılmıştır: bit 0 normal map bağlı, bit 1 alfa maskesi, bit 2 saydam (harmanlanır).
	struct CATALYST_API MaterialLayout {
		static constexpr uint32_t FlagNormalMap = 1;
		static constexpr uint32_t FlagAlphaMask = 2;
		static constexpr uint32_t FlagTransparent = 4;	// AlphaMode::Blend: shader sisi kendisi uygular (Fog.hlsli: applyFog)

		uint32_t uniformBufferSize = 0;		// 0: materyal cbuffer'ı yok
		uint32_t uniformBinding = 0;
		std::vector<MaterialParameterInfo> parameters;
		std::vector<MaterialTextureInfo> textures;
		std::vector<uint32_t> samplerBindings;
		int32_t flagsOffset = -1;

		const MaterialParameterInfo* findParameter(std::string_view name) const;
		const MaterialTextureInfo* findTexture(std::string_view name) const;
		static MaterialLayout fromReflection(const RHI::ShaderReflection& reflection);
	};

	// Materyalin kaydedilen hali (.cmat dosyası): shader + parametre değerleri + texture'lar + çizim ayarları.
	// Renk parametreleri kullanıcının gördüğü (sRGB) değerle saklanır. Shader'da olmayan değerler silinmez (shader
	// değişip parametre geri gelirse değer korunur); eksik olanlar varsayılanını alır.
	struct MaterialDefinition {
		UUID shader = BuiltinAssets::LitShader;
		std::map<std::string, Vector4, std::less<>> parameters;
		std::map<std::string, UUID, std::less<>> textures;
		AlphaMode alphaMode = AlphaMode::Opaque;	// Blend şimdilik opak çizilir (sıralı saydamlık Faz 10)
		bool doubleSided = false;

		bool operator==(const MaterialDefinition&) const = default;
	};

	// Boş texture yuvaları için yedekler ve paylaşılan sampler.
	struct MaterialDefaults {
		RHI::TextureHandle white;
		RHI::TextureHandle flatNormal;
		RHI::SamplerHandle sampler;
	};

	// Bir materyalin GPU tarafı: uniform buffer + resource set (set 1).
	class CATALYST_API GpuMaterial {
	public:
		using TextureResolver = std::function<RHI::TextureHandle(UUID texture)>;

		// Yeniden çağrılabilir (değerler/texture'lar ya da shader değişince). resolveTexture geçersiz handle dönerse
		// yuvaya varsayılan bağlanır.
		void build(RHI::Device& device, RHI::ShaderHandle shader, const MaterialLayout& layout, const MaterialDefinition& definition,
			const TextureResolver& resolveTexture, const MaterialDefaults& defaults, const std::string& name);
		void destroy(RHI::Device& device);

		bool isValid() const { return m_resourceSet.isValid() && m_shader.isValid(); }
		RHI::ShaderHandle getShader() const { return m_shader; }
		RHI::ResourceSetHandle getResourceSet() const { return m_resourceSet; }
		AlphaMode getAlphaMode() const { return m_alphaMode; }
		bool isDoubleSided() const { return m_doubleSided; }
	private:
		RHI::ShaderHandle m_shader;
		RHI::BufferHandle m_uniforms;
		uint32_t m_uniformSize = 0;
		RHI::ResourceSetHandle m_resourceSet;
		std::vector<RHI::TextureHandle> m_boundTextures;	// resource set'teki texture'lar (değişmediyse set yeniden kurulmaz)
		RHI::SamplerHandle m_boundSampler;
		RHI::BufferHandle m_boundUniforms;
		AlphaMode m_alphaMode = AlphaMode::Opaque;
		bool m_doubleSided = false;
	};
}
