#pragma once
#include "EditorContext.h"

#include <string>
#include <vector>

namespace Catalyst::Editor {
	class ContentBrowserPanel;
	class SceneViewPanel;

	// Geliştirme: editörün gerçek kod yollarını (GPU'dan seçme, sürükle-bırakla materyal atama, komutlar ve undo)
	// arayüze dokunmadan, frame frame çalıştıran test. `CatalystEditor --self-test`; sonuç log'a ve çıkış koduna
	// (başarısız adım sayısı) yazılır. Kullanıcı görmez (Dist'te derlenmez).
	class EditorSelfTest {
	public:
		EditorSelfTest(EditorContext& context, SceneViewPanel& sceneView, ContentBrowserPanel& contentBrowser)
			: m_context(context), m_sceneView(sceneView), m_contentBrowser(contentBrowser) {}
		// Her frame, sahne çizilmeden önce.
		void update();
		bool isFinished() const { return m_finished; }
		int getFailures() const { return m_failures; }
	private:
		void check(bool condition, const std::string& name);
		bool findTarget();
		Vector3 pointOf(Entity entity) const;

		EditorContext& m_context;
		SceneViewPanel& m_sceneView;
		ContentBrowserPanel& m_contentBrowser;
		std::vector<UUID> m_thumbnailAssets;
		int m_stepFrames = 0;
		int m_step = 0;
		int m_frames = 0;
		int m_failures = 0;
		int m_passes = 0;
		bool m_finished = false;
		Entity m_target;
		UUID m_material = UUID::invalid();
		UUID m_created = UUID::invalid();
		std::string m_before;
	};
}
