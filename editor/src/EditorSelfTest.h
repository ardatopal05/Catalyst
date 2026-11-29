#pragma once
#include "EditorContext.h"

#include <functional>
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
		// basic: seçme, materyal bırakma, komutlar, önizlemeler (herhangi bir projede).
		// workflow: roadmap 7 bitti kriterinin ilk yarısı (şablondan yeni projede): model sürükle, ışık/kamera ekle,
		//   yerleştir, Inspector'dan değiştir + undo, Rotator ekle, kaydet. reopen: ikinci yarısı (editör yeniden açılınca):
		//   aynı sahne, Play'de Rotator çalışır, Stop'ta sahne Play öncesi halinde.
		enum class Mode : uint8_t { Basic, Workflow, Reopen };
		struct Hooks {
			std::function<bool()> save;
			std::function<void()> play, stop;
		};
		EditorSelfTest(EditorContext& context, SceneViewPanel& sceneView, ContentBrowserPanel& contentBrowser, Mode mode, Hooks hooks)
			: m_context(context), m_sceneView(sceneView), m_contentBrowser(contentBrowser), m_hooks(std::move(hooks)),
			m_step(mode == Mode::Workflow ? 200 : mode == Mode::Reopen ? 300 : 0) {}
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
		Hooks m_hooks;
		std::vector<UUID> m_thumbnailAssets;
		int m_stepFrames = 0;
		int m_step = 0;
		UUID m_root = UUID::invalid();
		Quaternion m_rotationBefore;
		std::string m_sceneText;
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
