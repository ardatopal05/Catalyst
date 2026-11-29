#include "EditorSelfTest.h"
#include "Commands/SceneCommands.h"
#include "EditorActions.h"
#include "Panels/ContentBrowserPanel.h"
#include "Panels/ViewportPanels.h"

#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

void EditorSelfTest::check(bool condition, const std::string& name) {
	if (condition) {
		++m_passes;
		CATALYST_INFO("SELFTEST GEÇTİ: {0}", name);
	}
	else {
		++m_failures;
		CATALYST_ERROR("SELFTEST BAŞARISIZ: {0}", name);
	}
}

Vector3 EditorSelfTest::pointOf(Entity entity) const {
	// Mesh'in dünyadaki sınırlarının merkezi (orijin mesh'in üstünde olmayabilir: ör. bir direğin dibi).
	const MeshRenderer* renderer = entity.getComponent<MeshRenderer>();
	const GpuMesh* mesh = renderer ? m_context.assets->getMesh(renderer->mesh.getID()) : nullptr;
	if (mesh && mesh->bounds.isValid())
		return fromGlm(mesh->bounds.transformed(toGlm(entity.getTransform().getWorldMatrix())).getCenter());
	return entity.getTransform().getWorldPosition();
}

bool EditorSelfTest::findTarget() {
	// Kameraya en yakın, görünen, MeshRenderer'lı bir entity: önünde başka bir nesne olma ihtimali en az.
	Scene& scene = *m_context.editScene;
	const Vector3 camera = m_sceneView.getCamera().getTransform().position;
	float best = 1.0e9f;
	m_target = {};
	for (const Entity entity : scene.findEntitiesWith<MeshRenderer>()) {
		if (!entity.isActiveInHierarchy())
			continue;
		const Vector3 point = pointOf(entity);
		if (!m_sceneView.worldToPixel(point))
			continue;
		const float distance = (point - camera).length();
		if (distance < best) {
			best = distance;
			m_target = entity;
		}
	}
	return m_target.isValid();
}

void EditorSelfTest::update() {
	if (m_finished)
		return;
	++m_frames;
	switch (m_step) {
	case 0:
		// Asset'ler yüklensin, görünüm birkaç kez çizilsin.
		if (m_frames < 30)
			return;
		m_context.assets->waitForLoads();
		if (!findTarget()) {
			check(false, "görünümde seçilecek bir nesne var");
			m_step = 100;
			return;
		}
		CATALYST_INFO("SELFTEST: hedef '{0}'", m_target.getName());
		m_context.selection.clear();
		m_sceneView.requestPick(*m_sceneView.worldToPixel(pointOf(m_target)));
		m_step = 1;
		return;
	case 1:
		if (m_sceneView.isPickPending())
			return;
		if (m_context.selection.getPrimary() != m_target.getID()) {
			const Entity picked = m_context.editScene->findByID(m_context.selection.getPrimary());
			CATALYST_WARN("SELFTEST: seçilen '{0}'", picked ? picked.getName() : std::string("(hiçbiri)"));
		}
		check(m_context.selection.getPrimary() == m_target.getID(), "nesneye tıklayınca o seçilir (GPU kimlik geçişi + okuma)");
		// Gökyüzü: sol üst köşe
		m_sceneView.requestPick(ImVec2(3.0f, 3.0f));
		m_step = 2;
		return;
	case 2: {
		if (m_sceneView.isPickPending())
			return;
		check(!m_context.selection.hasEntities(), "boşluğa tıklayınca seçim kalkar");
		// Materyal sürükle-bırak: hedefin materyalinden farklı bir materyal asset'i.
		const MeshRenderer* renderer = m_target.getComponent<MeshRenderer>();
		const UUID current = renderer && !renderer->materials.empty() ? renderer->materials.front().getID() : UUID::invalid();
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if (metadata->type == AssetType::Material && metadata->id != current && !metadata->missing) {
				m_material = metadata->id;
				break;
			}
		}
		if (!m_material.isValid()) {
			check(false, "projede materyal var");
			m_step = 4;
			return;
		}
		m_before = captureComponent(m_target, { "MeshRenderer" });
		m_sceneView.requestPick(*m_sceneView.worldToPixel(pointOf(m_target)), m_material);
		m_step = 3;
		return;
	}
	case 3: {
		if (m_sceneView.isPickPending())
			return;
		const MeshRenderer* renderer = m_target.getComponent<MeshRenderer>();
		check(renderer && !renderer->materials.empty() && renderer->materials.front().getID() == m_material, "bırakılan materyal tıklanan nesneye atanır");
		m_context.history.undo(m_context);
		check(captureComponent(m_target, { "MeshRenderer" }) == m_before, "materyal atama undo ile geri alınır");
		m_step = 4;
		return;
	}
	case 4: {
		const size_t count = m_context.editScene->getEntityCount();
		const Entity cube = Actions::createEntity(m_context, Actions::CreateKind::Cube);
		m_created = cube ? cube.getID() : UUID::invalid();
		check(cube && m_context.editScene->getEntityCount() == count + 1 && m_context.selection.getPrimary() == m_created, "oluştur: entity eklenir ve seçilir");
		m_context.history.undo(m_context);
		check(!m_context.editScene->findByID(m_created) && m_context.editScene->getEntityCount() == count, "oluşturma undo ile geri alınır");
		m_context.history.redo(m_context);
		check(m_context.editScene->findByID(m_created).isValid(), "redo aynı kimlikle geri getirir");
		m_context.history.undo(m_context);
		// Önizlemeler: ilk materyalin klasörü açılır, materyal ve modellerin önizlemeleri çizilene kadar beklenir.
		auto* assets = dynamic_cast<EditorAssetManager*>(m_context.assets);
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if ((metadata->type == AssetType::Material || metadata->type == AssetType::Model) && metadata->hasFile() && !metadata->missing)
				m_thumbnailAssets.push_back(metadata->id);
		}
		for (const UUID id : m_thumbnailAssets) {
			const AssetMetadata* metadata = m_context.assets->getMetadata(id);
			if (assets && metadata->type == AssetType::Material) {
				m_contentBrowser.navigate(assets->getRegistry().getAbsolutePath(*metadata).parent_path());
				break;
			}
		}
		m_step = m_thumbnailAssets.empty() ? 100 : 5;
		m_stepFrames = 0;
		return;
	}
	case 5: {
		size_t ready = 0;
		for (const UUID id : m_thumbnailAssets)
			ready += m_contentBrowser.getThumbnails().get(m_context, id).isValid() ? 1 : 0;
		if (ready < m_thumbnailAssets.size() && ++m_stepFrames < 900)
			return;
		check(ready == m_thumbnailAssets.size(), std::format("materyal ve model önizlemeleri çizilir ({}/{})", ready, m_thumbnailAssets.size()));
		m_step = 6;
		m_stepFrames = 0;
		return;
	}
	case 6:
		// Ekran görüntüsü alınabilsin diye biraz beklenir.
		if (++m_stepFrames < 180)
			return;
		m_step = 100;
		return;
	default:
		CATALYST_INFO("SELFTEST bitti: {0} geçti, {1} başarısız", m_passes, m_failures);
		m_finished = true;
		return;
	}
}
