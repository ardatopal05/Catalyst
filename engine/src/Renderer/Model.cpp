#include "Renderer/Model.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/Transform.h"
#include "Math/MathInterop.h"
#include "Renderer/TextureLoader.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <map>

using namespace Catalyst;

bool Model::load(RHI::Device& device, const MaterialDefaults& defaults, std::string_view path, std::string* error) {
	CATALYST_PROFILE_FUNCTION();
	const auto start = std::chrono::steady_clock::now();
	std::string loadError;
	std::optional<ModelData> data = ModelLoader::loadGLTF(FileSystem::resolve(path), &loadError);
	if (!data) {
		if (error) *error = loadError;
		return false;
	}
	create(device, defaults, *data, std::filesystem::path(path).stem().string());
	m_sourcePath = FileSystem::resolve(path);
	const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	CATALYST_CORE_INFO("Model yüklendi: {0} ({1} mesh, {2} örnek, {3} materyal, {4} texture, {5} üçgen, {6:.0f} ms)",
		path, m_meshes.size(), m_instances.size(), m_materials.size(), m_textures.size(), getTriangleCount(), milliseconds);
	return true;
}

void Model::create(RHI::Device& device, const MaterialDefaults& defaults, const ModelData& data, const std::string& name) {
	destroy(device);
	m_name = name;
	m_instances = data.instances;
	m_bounds = data.bounds;

	// Asset verisi büyük: RHI kopya tutmaz, cihaz yeniden kurulunca reupload dosyadan yükler.
	constexpr RHI::RecreatePolicy policy = RHI::RecreatePolicy::OwnerReuploads;
	for (size_t i = 0; i < data.meshes.size(); ++i)
		m_meshes.push_back(Mesh::create(device, data.meshes[i], std::format("{}.Mesh{}", name, i), policy));

	// Texture'lar materyallerdeki kullanımına göre oluşturulur: renk -> sRGB, veri -> linear (roadmap 3.3).
	// Aynı görüntü iki şekilde kullanılıyorsa iki ayrı texture olur.
	std::map<std::pair<int, ColorSpace>, RHI::TextureHandle> textures;
	const auto texture = [&](int image, ColorSpace colorSpace) -> RHI::TextureHandle {
		if (image < 0 || static_cast<size_t>(image) >= data.images.size() || !data.images[image].isValid())
			return {};
		auto [it, inserted] = textures.try_emplace({ image, colorSpace });
		if (inserted) {
			it->second = TextureLoader::create(device, data.images[image], colorSpace, std::format("{}.{}", name, data.imageNames[image]), true, policy);
			m_textures.push_back(it->second);
			m_textureSources.push_back({ image, it->second });
		}
		return it->second;
	};

	for (const ModelMaterial& source : data.materials) {
		MaterialProperties properties;
		properties.baseColor = source.baseColorFactor;
		properties.emissive = source.emissiveFactor;
		properties.normalScale = source.normalScale;
		properties.alphaMode = source.alphaMode;
		properties.alphaCutoff = source.alphaCutoff;
		properties.doubleSided = source.doubleSided;
		properties.albedoMap = texture(source.baseColorImage, ColorSpace::SRGB);
		properties.normalMap = texture(source.normalImage, ColorSpace::Linear);
		properties.emissiveMap = texture(source.emissiveImage, ColorSpace::SRGB);
		// PBR -> Blinn-Phong yaklaşımı (Faz 10'da PBR'da doğrudan kullanılacak): pürüzlüyse yansıma geniş ve zayıf.
		const float roughness = std::clamp(source.roughnessFactor, 0.05f, 1.0f);
		properties.shininess = std::clamp(2.0f / (roughness * roughness * roughness * roughness) - 2.0f, 4.0f, 256.0f);
		properties.specular = 0.04f + 0.6f * (1.0f - roughness) * (0.5f + 0.5f * source.metallicFactor);

		Material material;
		material.create(device, defaults, properties, std::format("{}.{}", name, source.name));
		m_materials.push_back(std::move(material));
	}
}

void Model::destroy(RHI::Device& device) {
	for (Material& material : m_materials)
		material.destroy(device);
	for (Mesh& mesh : m_meshes)
		mesh.destroy(device);
	for (RHI::TextureHandle texture : m_textures)
		device.destroyTexture(texture);
	m_materials.clear();
	m_meshes.clear();
	m_textures.clear();
	m_textureSources.clear();
	m_instances.clear();
	m_bounds = {};
	m_sourcePath.clear();
}

bool Model::reupload(RHI::Device& device) {
	if (m_sourcePath.empty() || m_meshes.empty())
		return false;
	CATALYST_PROFILE_FUNCTION();
	const auto start = std::chrono::steady_clock::now();
	std::string error;
	const std::optional<ModelData> data = ModelLoader::loadGLTF(m_sourcePath, &error);
	if (!data || data->meshes.size() != m_meshes.size()) {
		CATALYST_CORE_ERROR("Model '{0}' yeniden yüklenemedi ({1}); GPU içeriği eksik kalacak.", m_name, data ? "dosya değişmiş" : error);
		return false;
	}
	bool complete = true;
	for (size_t i = 0; i < m_meshes.size(); ++i)
		complete &= m_meshes[i].upload(device, data->meshes[i]);
	for (const TextureSource& source : m_textureSources) {
		const Image& image = data->images[static_cast<size_t>(source.image)];
		const RHI::TextureDesc* desc = device.getTextureDesc(source.texture);
		if (!desc || image.width != desc->width || image.height != desc->height) {
			complete = false;
			continue;
		}
		device.updateTexture(source.texture, image.pixels);	// mip 0; diğer seviyeler yeniden üretilir
	}
	const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	if (complete)
		CATALYST_CORE_INFO("Model '{0}' GPU'ya yeniden yüklendi ({1:.0f} ms)", m_name, milliseconds);
	else
		CATALYST_CORE_ERROR("Model '{0}': dosya değişmiş, bazı mesh/texture'lar yeniden yüklenemedi.", m_name);
	return complete;
}

Entity Model::instantiate(Scene& scene) const {
	return instantiate(scene, Entity());
}

Entity Model::instantiate(Scene& scene, Entity parent) const {
	const Entity root = scene.createEntity(m_name.empty() ? "Model" : m_name, parent);
	for (size_t i = 0; i < m_instances.size(); ++i) {
		const ModelInstance& instance = m_instances[i];
		if (instance.meshIndex >= m_meshes.size())
			continue;
		const Entity child = scene.createEntity(instance.name.empty() ? std::format("Mesh {}", i) : instance.name, root);
		child.getTransform() = Transform::fromMatrix(fromGlm(instance.transform));
		const Mesh& mesh = m_meshes[instance.meshIndex];
		MeshRenderer& renderer = child.addComponent<MeshRenderer>();
		renderer.mesh = &mesh;
		// Her submesh'in materyali (glTF primitive'inin materyali) MeshRenderer'da aynı sıradaki yuvaya.
		for (const Submesh& submesh : mesh.submeshes)
			renderer.materials.push_back(&m_materials[submesh.materialIndex < m_materials.size() ? submesh.materialIndex : 0]);
	}
	return root;
}

uint32_t Model::getTriangleCount() const {
	uint32_t triangles = 0;
	for (const ModelInstance& instance : m_instances)
		if (instance.meshIndex < m_meshes.size())
			triangles += m_meshes[instance.meshIndex].indexCount / 3;
	return triangles;
}
