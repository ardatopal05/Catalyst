#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <string>

namespace Catalyst {
	namespace RHI { class Device; }

	enum class AlphaMode : uint8_t { Opaque, Mask, Blend };

	// Materyalin parametreleri (geçici materyal modeli, roadmap 3.6; Faz 6'da shader'a göre parametreleri reflection'dan
	// gelen materyal asset'leri). Renk alanları linear'dır (glTF ile aynı).
	struct MaterialProperties {
		glm::vec4 baseColor{ 1.0f };
		glm::vec3 emissive{ 0.0f };
		float normalScale = 1.0f;
		float specular = 0.5f;
		float shininess = 32.0f;
		AlphaMode alphaMode = AlphaMode::Opaque;	// Blend şimdilik Opaque gibi çizilir (sıralı saydamlık Faz 10)
		float alphaCutoff = 0.5f;
		bool doubleSided = false;
		RHI::TextureHandle albedoMap;	// sRGB; geçersiz: beyaz
		RHI::TextureHandle normalMap;	// linear; geçersiz: normal map yok
		RHI::TextureHandle emissiveMap;	// sRGB; geçersiz: beyaz (yalnızca emissive rengi)
	};

	// Boş texture yuvaları için yedekler ve paylaşılan sampler (SceneRenderer sağlar).
	struct MaterialDefaults {
		RHI::TextureHandle white;
		RHI::TextureHandle flatNormal;
		RHI::SamplerHandle sampler;
	};

	// Lit.hlsl'deki `cbuffer Material` ile birebir aynı düzen (D3D12 cbuffer kuralları).
	struct MaterialUniforms {
		glm::vec4 baseColor;
		glm::vec4 emissive;
		float normalScale;
		float specular;
		float shininess;
		float alphaCutoff;
		uint32_t flags;
		float padding[3];
	};
	static_assert(sizeof(MaterialUniforms) == 64);

	class CATALYST_API Material {
	public:
		static constexpr uint32_t FlagNormalMap = 1;
		static constexpr uint32_t FlagAlphaMask = 2;

		void create(RHI::Device& device, const MaterialDefaults& defaults, const MaterialProperties& properties, const std::string& name);
		void destroy(RHI::Device& device);

		// Değişiklikleri GPU'ya yazar; texture'lar değiştiyse resource set yeniden kurulur.
		void setProperties(RHI::Device& device, const MaterialProperties& properties);
		const MaterialProperties& getProperties() const { return m_properties; }
		const std::string& getName() const { return m_name; }

		bool isValid() const { return m_resourceSet.isValid(); }
		// HLSL space1: b0 materyal verisi, t0 albedo, t1 normal, t2 emissive, s0 sampler.
		RHI::ResourceSetHandle getResourceSet() const { return m_resourceSet; }
	private:
		void writeUniforms(RHI::Device& device);
		void rebuildResourceSet(RHI::Device& device);

		MaterialProperties m_properties;
		MaterialDefaults m_defaults;
		RHI::BufferHandle m_uniforms;
		RHI::ResourceSetHandle m_resourceSet;
		std::string m_name;
	};
}
