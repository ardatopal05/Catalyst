#include "ThumbnailRenderer.h"
#include "EditorContext.h"

#include <algorithm>

using namespace Catalyst;
using namespace Catalyst::Editor;

RHI::TextureHandle ThumbnailRenderer::get(EditorContext& context, UUID asset) {
	const auto it = m_entries.find(asset);
	if (it == m_entries.end()) {
		auto entry = std::make_unique<Entry>();
		entry->display = RenderTarget({ RHI::Format::R8G8B8A8_UNorm, RHI::Format::Unknown, "Thumbnail.Display" });
		m_entries.emplace(asset, std::move(entry));
		m_queue.push_back(asset);
		return {};
	}
	Entry& entry = *it->second;
	// Asset'ler değiştiyse (yükleme bitti, materyal düzenlendi) yeniden çizilir.
	if (entry.generation != context.assets->getGeneration() && std::find(m_queue.begin(), m_queue.end(), asset) == m_queue.end())
		m_queue.push_back(asset);
	return entry.ready ? entry.display.getColor() : RHI::TextureHandle();
}

bool ThumbnailRenderer::buildPreview(EditorContext& context, UUID asset, AABB& bounds) {
	AssetManager& assets = *context.assets;
	const AssetMetadata* metadata = assets.getMetadata(asset);
	if (!metadata)
		return false;
	m_scene = std::make_unique<Scene>("Önizleme");
	m_scene->getEnvironment().sky = SkyMode::Atmosphere;	// yansımalarda gökyüzü (metaller tanınır)
	m_scene->getEnvironment().exposureMode = ExposureMode::Fixed;	// her asset aynı ışıkta: karşılaştırılabilir
	const Entity sun = m_scene->createEntity("Güneş");
	Light& light = sun.addComponent<Light>();
	light.type = LightType::Directional;
	light.intensity = 2.2f;
	sun.getTransform().rotation = Quaternion::euler(-40.0f, -35.0f, 0.0f);

	const auto addMesh = [&](UUID mesh, UUID material) -> bool {
		const GpuMesh* gpu = assets.getMesh(mesh);
		if (!gpu || !gpu->bounds.isValid() || (material.isValid() && !assets.getMaterial(material)))
			return false;
		const Entity entity = m_scene->createEntity("Önizleme");
		MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
		renderer.mesh = Mesh(mesh);
		if (material.isValid())
			renderer.materials = { Material(material) };
		bounds = gpu->bounds;
		return true;
	};
	switch (metadata->type) {
	case AssetType::Material:
		return addMesh(BuiltinAssets::SphereMesh, asset);
	case AssetType::Mesh:
		return addMesh(asset, UUID::invalid());
	case AssetType::Model: {
		const ModelAsset* model = assets.getModel(asset);
		if (!model || !model->bounds.isValid())
			return false;
		// Modelin bütün mesh'leri yüklenmiş olmalı (instantiateModel beklemez).
		for (const UUID mesh : model->meshes) {
			if (!assets.getMesh(mesh))
				return false;
		}
		if (!instantiateModel(assets, *m_scene, asset))
			return false;
		bounds = model->bounds;
		return true;
	}
	default:
		return false;
	}
}

void ThumbnailRenderer::render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList) {
	if (m_queue.empty() || !context.renderer || !context.assets)
		return;
	// Sırada bekleyenlerden ilk hazır olanı (yüklenmemişler sonraki frame'lere kalır).
	for (size_t i = 0; i < m_queue.size(); ++i) {
		const UUID asset = m_queue[i];
		const auto it = m_entries.find(asset);
		if (it == m_entries.end()) {
			m_queue.erase(m_queue.begin() + static_cast<ptrdiff_t>(i));
			return;
		}
		AABB bounds;
		const uint64_t generation = context.assets->getGeneration();
		if (!buildPreview(context, asset, bounds))
			continue;
		Entry& entry = *it->second;
		entry.display.resize(device, Size, Size);
		// Kamera: sınırların hepsi görünecek uzaklıkta, hafif yukarıdan ve yandan.
		Camera camera;
		camera.fieldOfView = 30.0f;
		camera.backgroundColor = Color(0.13f, 0.13f, 0.14f);
		const glm::vec3 center = bounds.getCenter();
		const float radius = std::max(glm::length(bounds.getExtents()), 0.01f);
		const float distance = radius / std::sin(glm::radians(camera.fieldOfView * 0.5f)) * 1.05f;
		camera.nearClip = std::max(distance - radius * 2.0f, 0.001f);
		camera.farClip = distance + radius * 2.0f;
		const glm::vec3 direction = glm::normalize(glm::vec3(0.65f, 0.45f, 1.0f));
		Transform transform;
		transform.position = fromGlm(center + direction * distance);
		transform.lookAt(fromGlm(center));
		RenderView view = RenderView::create(entry.display, camera, transform);
		view.name = "Önizleme";
		view.debugDraw = false;	// sahne görünümünün ızgarası/çizgileri önizlemeye girmesin
		view.adaptExposure = false;
		view.drawSky = false;	// düz arka plan; ışık ve yansımalar yine gökyüzünden
		context.renderer->render(commandList, *m_scene, view);
		entry.generation = generation;
		entry.ready = true;
		m_queue.erase(m_queue.begin() + static_cast<ptrdiff_t>(i));
		return;
	}
}

void ThumbnailRenderer::destroy(RHI::Device& device) {
	for (auto& [id, entry] : m_entries) {
		entry->display.destroy(device);
	}
	m_entries.clear();
	m_queue.clear();
	m_scene.reset();
}
