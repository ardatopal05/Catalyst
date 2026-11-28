#include "Renderer/Material.h"
#include "RHI/RHIDevice.h"

using namespace Catalyst;

void Material::create(RHI::Device& device, const MaterialDefaults& defaults, const MaterialProperties& properties, const std::string& name) {
	m_defaults = defaults;
	m_properties = properties;
	m_name = name;
	// Nadiren değişir: GPU belleğinde, kopyası RHI'de (cihaz yeniden kurulunca son hali yüklenir).
	m_uniforms = device.createBuffer({
		.size = sizeof(MaterialUniforms),
		.usage = RHI::BufferUsage::Uniform,
		.debugName = name + ".Material",
	});
	writeUniforms(device);
	rebuildResourceSet(device);
}

void Material::destroy(RHI::Device& device) {
	device.destroyResourceSet(m_resourceSet);
	device.destroyBuffer(m_uniforms);
	m_resourceSet = {};
	m_uniforms = {};
}

void Material::setProperties(RHI::Device& device, const MaterialProperties& properties) {
	const bool texturesChanged = properties.albedoMap != m_properties.albedoMap || properties.normalMap != m_properties.normalMap
		|| properties.emissiveMap != m_properties.emissiveMap;
	m_properties = properties;
	writeUniforms(device);
	if (texturesChanged)
		rebuildResourceSet(device);
}

void Material::writeUniforms(RHI::Device& device) {
	MaterialUniforms uniforms{};
	uniforms.baseColor = m_properties.baseColor;
	uniforms.emissive = glm::vec4(m_properties.emissive, 0.0f);
	uniforms.normalScale = m_properties.normalScale;
	uniforms.specular = m_properties.specular;
	uniforms.shininess = m_properties.shininess;
	uniforms.alphaCutoff = m_properties.alphaCutoff;
	if (m_properties.normalMap.isValid())
		uniforms.flags |= FlagNormalMap;
	if (m_properties.alphaMode == AlphaMode::Mask)
		uniforms.flags |= FlagAlphaMask;
	device.updateBuffer(m_uniforms, uniforms);
}

void Material::rebuildResourceSet(RHI::Device& device) {
	device.destroyResourceSet(m_resourceSet);
	const auto orDefault = [](RHI::TextureHandle texture, RHI::TextureHandle fallback) { return texture.isValid() ? texture : fallback; };
	m_resourceSet = device.createResourceSet({
		.buffers = { { .binding = 0, .buffer = m_uniforms } },
		.textures = {
			{ .binding = 0, .texture = orDefault(m_properties.albedoMap, m_defaults.white) },
			{ .binding = 1, .texture = orDefault(m_properties.normalMap, m_defaults.flatNormal) },
			{ .binding = 2, .texture = orDefault(m_properties.emissiveMap, m_defaults.white) },
		},
		.samplers = { { .binding = 0, .sampler = m_defaults.sampler } },
		.debugName = m_name,
	});
}
