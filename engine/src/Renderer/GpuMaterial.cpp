#include "Renderer/GpuMaterial.h"
#include "Catalyst/Math/Color.h"
#include "RHI/RHIDevice.h"
#include "RHI/ShaderCompiler.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

using namespace Catalyst;

namespace {
	bool containsIgnoreCase(std::string_view text, std::string_view part) {
		const auto it = std::search(text.begin(), text.end(), part.begin(), part.end(),
			[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
		return it != text.end();
	}

	std::string displayName(std::string_view uniformName) {
		return std::string(uniformName.starts_with("u_") ? uniformName.substr(2) : uniformName);
	}

	// Bilinen parametrelerin varsayılanları (varsayılan Lit shader); bilinmeyenler sıfır, renkler beyaz.
	Vector4 defaultValueFor(std::string_view name, MaterialParameterType type) {
		if (name == "NormalScale") return Vector4(1.0f, 0.0f, 0.0f, 0.0f);
		if (name == "Roughness") return Vector4(0.5f, 0.0f, 0.0f, 0.0f);
		if (name == "OcclusionStrength") return Vector4(1.0f, 0.0f, 0.0f, 0.0f);
		if (name == "EmissiveIntensity") return Vector4(1.0f, 0.0f, 0.0f, 0.0f);
		if (name == "AlphaCutoff") return Vector4(0.5f, 0.0f, 0.0f, 0.0f);
		if (name == "Tiling") return Vector4(1.0f, 1.0f, 0.0f, 0.0f);
		if (type == MaterialParameterType::Color3 || type == MaterialParameterType::Color4)
			return containsIgnoreCase(name, "Emissive") ? Vector4(0.0f, 0.0f, 0.0f, 1.0f) : Vector4(1.0f, 1.0f, 1.0f, 1.0f);
		return {};
	}

	float srgbToLinear(float value) {
		return Color(value, value, value).toLinear().r;
	}
}

const char* Catalyst::alphaModeName(AlphaMode mode) {
	switch (mode) {
	case AlphaMode::Opaque: return "Opaque";
	case AlphaMode::Mask: return "Mask";
	case AlphaMode::Blend: return "Blend";
	}
	return "Opaque";
}

AlphaMode Catalyst::alphaModeFromString(std::string_view text) {
	if (text == "Mask") return AlphaMode::Mask;
	if (text == "Blend") return AlphaMode::Blend;
	return AlphaMode::Opaque;
}

const MaterialParameterInfo* MaterialLayout::findParameter(std::string_view name) const {
	const auto it = std::find_if(parameters.begin(), parameters.end(), [&](const MaterialParameterInfo& p) { return p.name == name; });
	return it != parameters.end() ? &*it : nullptr;
}

const MaterialTextureInfo* MaterialLayout::findTexture(std::string_view name) const {
	const auto it = std::find_if(textures.begin(), textures.end(), [&](const MaterialTextureInfo& t) { return t.name == name; });
	return it != textures.end() ? &*it : nullptr;
}

MaterialLayout MaterialLayout::fromReflection(const RHI::ShaderReflection& reflection) {
	constexpr uint32_t MaterialSet = 1;
	MaterialLayout layout;
	for (const RHI::UniformBufferReflection& buffer : reflection.uniformBuffers) {
		if (buffer.set != MaterialSet)
			continue;
		layout.uniformBufferSize = buffer.size;
		layout.uniformBinding = buffer.binding;
		for (const RHI::UniformMemberReflection& member : buffer.members) {
			if (member.name == "u_Flags") {
				layout.flagsOffset = static_cast<int32_t>(member.offset);
				continue;
			}
			MaterialParameterInfo parameter;
			parameter.uniformName = member.name;
			parameter.name = displayName(member.name);
			parameter.offset = member.offset;
			const bool color = containsIgnoreCase(parameter.name, "Color");
			switch (member.type) {
			case RHI::ShaderValueType::Float: parameter.type = MaterialParameterType::Float; break;
			case RHI::ShaderValueType::Float2: parameter.type = MaterialParameterType::Float2; break;
			case RHI::ShaderValueType::Float3: parameter.type = color ? MaterialParameterType::Color3 : MaterialParameterType::Float3; break;
			case RHI::ShaderValueType::Float4: parameter.type = color ? MaterialParameterType::Color4 : MaterialParameterType::Float4; break;
			case RHI::ShaderValueType::Int: parameter.type = MaterialParameterType::Int; break;
			case RHI::ShaderValueType::UInt: parameter.type = MaterialParameterType::UInt; break;
			default: continue;	// matris, dizi, vektör tamsayılar: materyal parametresi değil
			}
			parameter.defaultValue = defaultValueFor(parameter.name, parameter.type);
			layout.parameters.push_back(std::move(parameter));
		}
		break;	// set 1'de tek materyal buffer'ı
	}
	for (const RHI::ResourceReflection& texture : reflection.textures) {
		if (texture.set != MaterialSet)
			continue;
		MaterialTextureInfo info;
		info.uniformName = texture.name;
		info.name = displayName(texture.name);
		info.binding = texture.binding;
		info.normalMap = containsIgnoreCase(info.name, "Normal");
		layout.textures.push_back(std::move(info));
	}
	std::sort(layout.textures.begin(), layout.textures.end(), [](const auto& a, const auto& b) { return a.binding < b.binding; });
	for (const RHI::ResourceReflection& sampler : reflection.samplers) {
		if (sampler.set == MaterialSet)
			layout.samplerBindings.push_back(sampler.binding);
	}
	return layout;
}

void GpuMaterial::build(RHI::Device& device, RHI::ShaderHandle shader, const MaterialLayout& layout, const MaterialDefinition& definition,
	const TextureResolver& resolveTexture, const MaterialDefaults& defaults, const std::string& name) {
	m_shader = shader;
	m_alphaMode = definition.alphaMode;
	m_doubleSided = definition.doubleSided;

	// Uniform buffer: her parametre reflection'daki yerine; renkler sRGB -> linear.
	std::vector<std::byte> data(layout.uniformBufferSize);
	for (const MaterialParameterInfo& parameter : layout.parameters) {
		const auto it = definition.parameters.find(parameter.name);
		Vector4 value = it != definition.parameters.end() ? it->second : parameter.defaultValue;
		if (parameter.isColor()) {
			value.x = srgbToLinear(value.x);
			value.y = srgbToLinear(value.y);
			value.z = srgbToLinear(value.z);
		}
		std::byte* target = data.data() + parameter.offset;
		const auto writeFloats = [&](uint32_t count) {
			const float values[4] = { value.x, value.y, value.z, value.w };
			if (parameter.offset + count * sizeof(float) <= data.size())
				std::memcpy(target, values, count * sizeof(float));
		};
		switch (parameter.type) {
		case MaterialParameterType::Float: writeFloats(1); break;
		case MaterialParameterType::Float2: writeFloats(2); break;
		case MaterialParameterType::Float3:
		case MaterialParameterType::Color3: writeFloats(3); break;
		case MaterialParameterType::Float4:
		case MaterialParameterType::Color4: writeFloats(4); break;
		case MaterialParameterType::Int: {
			const int32_t integer = static_cast<int32_t>(value.x);
			if (parameter.offset + sizeof(integer) <= data.size())
				std::memcpy(target, &integer, sizeof(integer));
			break;
		}
		case MaterialParameterType::UInt: {
			const uint32_t integer = static_cast<uint32_t>(std::max(value.x, 0.0f));
			if (parameter.offset + sizeof(integer) <= data.size())
				std::memcpy(target, &integer, sizeof(integer));
			break;
		}
		}
	}

	// Texture'lar: atanmamış ya da yüklenmemiş yuvaya varsayılan.
	std::vector<RHI::TextureBinding> textures;
	uint32_t flags = 0;
	for (const MaterialTextureInfo& slot : layout.textures) {
		RHI::TextureHandle texture;
		if (const auto it = definition.textures.find(slot.name); it != definition.textures.end() && it->second.isValid()) {
			texture = resolveTexture(it->second);
			if (texture.isValid() && slot.normalMap)
				flags |= MaterialLayout::FlagNormalMap;
		}
		if (!texture.isValid())
			texture = slot.normalMap ? defaults.flatNormal : defaults.white;
		textures.push_back({ .binding = slot.binding, .texture = texture });
	}
	if (definition.alphaMode == AlphaMode::Mask)
		flags |= MaterialLayout::FlagAlphaMask;
	if (definition.alphaMode == AlphaMode::Blend)
		flags |= MaterialLayout::FlagTransparent;
	if (layout.flagsOffset >= 0 && static_cast<size_t>(layout.flagsOffset) + sizeof(flags) <= data.size())
		std::memcpy(data.data() + layout.flagsOffset, &flags, sizeof(flags));

	if (layout.uniformBufferSize > 0) {
		if (!m_uniforms.isValid() || m_uniformSize != layout.uniformBufferSize) {
			device.destroyBuffer(m_uniforms);
			// Nadiren değişir: GPU belleğinde, kopyası RHI'de (cihaz yeniden kurulunca son hali yüklenir).
			m_uniforms = device.createBuffer({ .size = layout.uniformBufferSize, .usage = RHI::BufferUsage::Uniform, .debugName = name + ".Material" });
			m_uniformSize = layout.uniformBufferSize;
		}
		device.updateBuffer(m_uniforms, std::span<const std::byte>(data));
	}

	// Yalnızca değerler değiştiyse (ör. script her frame rengi değiştiriyor) resource set aynı kalır.
	std::vector<RHI::TextureHandle> boundTextures;
	for (const RHI::TextureBinding& binding : textures)
		boundTextures.push_back(binding.texture);
	if (m_resourceSet.isValid() && boundTextures == m_boundTextures && defaults.sampler == m_boundSampler && m_uniforms == m_boundUniforms)
		return;
	m_boundTextures = std::move(boundTextures);
	m_boundSampler = defaults.sampler;
	m_boundUniforms = m_uniforms;

	RHI::ResourceSetDesc desc;
	if (m_uniforms.isValid() && layout.uniformBufferSize > 0)
		desc.buffers.push_back({ .binding = layout.uniformBinding, .buffer = m_uniforms });
	desc.textures = std::move(textures);
	for (uint32_t binding : layout.samplerBindings)
		desc.samplers.push_back({ .binding = binding, .sampler = defaults.sampler });
	desc.debugName = name;
	device.destroyResourceSet(m_resourceSet);
	m_resourceSet = device.createResourceSet(desc);
}

void GpuMaterial::destroy(RHI::Device& device) {
	device.destroyResourceSet(m_resourceSet);
	device.destroyBuffer(m_uniforms);
	m_resourceSet = {};
	m_uniforms = {};
	m_shader = {};
	m_uniformSize = 0;
	m_boundTextures.clear();
	m_boundSampler = {};
	m_boundUniforms = {};
}
