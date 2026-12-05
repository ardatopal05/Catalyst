#pragma once
#include "EditorContext.h"
#include "EditorInstance.h"
#include "EditorPreferences.h"
#include "EditorSelfTest.h"
#include "Panels/ConsolePanel.h"
#include "Panels/ContentBrowserPanel.h"
#include "Panels/HierarchyPanel.h"
#include "Panels/InspectorPanel.h"
#include "Panels/LightingPanel.h"
#include "Panels/RenderGraphPanel.h"
#include "Panels/SettingsWindows.h"
#include "Panels/ViewportPanels.h"
#include "Scripting/ExternalEditor.h"
#include "Scripting/ScriptingSystem.h"
#include "UI/DebugPanels.h"

#include <Catalyst.h>

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Editörün ana layer'ı (roadmap 7.2): açık proje ve sahne, Edit / Play / Pause, paneller, ana menü, araç çubuğu,
	// kısayollar. Motora yalnızca public API'si üzerinden bağlıdır.
	class EditorLayer final : public Layer {
	public:
		EditorLayer(Project project, std::filesystem::path resources);
		void onAttach() override;
		void onDetach() override;
		void onUpdate(Timestep ts) override;
		void onImGuiRender() override;
		void onEvent(Event& event) override;
		// --self-test: başarısız adım sayısı (main'in çıkış kodu).
		static int getExitCode() { return s_exitCode; }
	private:
		// Kaydedilmemiş değişiklik varken sorulacak, onaylanınca yapılacak işlem.
		enum class PendingAction : uint8_t { None, NewScene, OpenScene, Quit, OpenPrefab, ClosePrefab };

		// Sahne dosyaları
		void newScene();
		bool openScene(UUID asset);
		bool saveScene();
		bool saveSceneAs(const std::string& name);
		void requestAction(PendingAction action, UUID scene = UUID::invalid());
		void runAction(PendingAction action, UUID scene);
		std::filesystem::path getScenePath(UUID asset) const;
		// Prefab düzenleme modu (Unity: Prefab Mode): açık sahne bir kenara konur, prefab'ın içeriği ayrı bir sahne olarak
		// düzenlenir; kaydedince bütün örnekler güncellenir. Kapatınca sahneye (seçimi ve undo geçmişiyle) dönülür.
		void openPrefab(UUID prefab);
		void closePrefab();
		bool savePrefab();
		std::filesystem::path getPrefabPath(UUID asset) const;
		// Kullanıcıya özel editör durumu (son açık sahne): Library/EditorState.yaml, git'e girmez.
		UUID loadLastScene() const;
		void saveLastScene() const;

		// Play modu
		void play();
		void simulate();
		void stop();
		void togglePause();

		void handleShortcuts();
		void drawDockSpace();
		void buildDefaultLayout(unsigned int dockspace);
		void drawMenuBar();
		void drawToolbar();
		void drawScriptStatus();
		void drawNotifications();
		void notify(ScriptingSystem::Notification::Kind kind, std::string text);
		// Visual Studio'da F5: öne gel, Oyun görünümüne geç, en yeni script'ler yüklenince Play.
		void requestPlayFromDebugger();
		void updatePlayRequest();
		void drawModals();
		void updateTitle();

		EditorContext m_context;
		std::filesystem::path m_resources;
		std::unique_ptr<SceneRenderer> m_renderer;
		// Projenin oyun kodu (GameModule): sahneden önce yüklenir, sahneden sonra boşaltılır (Behaviour'ların kodu orada).
		std::unique_ptr<ScriptingSystem> m_scripting;
		std::unique_ptr<ExternalEditor> m_externalEditor;	// script'leri Visual Studio / VS Code'da açar
		ExternalEditorKind getExternalEditor() const;
		std::unique_ptr<EditorInstance> m_instance;	// açık editörün adresi (F5 bulur)
		bool m_playRequested = false;
		std::chrono::steady_clock::time_point m_playRequestTime{};
		struct Toast {
			ScriptingSystem::Notification::Kind kind;
			std::string text;
			double time = 0.0;
		};
		std::vector<Toast> m_toasts;
		std::optional<ExternalEditorKind> m_externalEditorOverride;	// komut satırı: --external-editor=<tür> (geliştirme)

		HierarchyPanel m_hierarchy;
		InspectorPanel m_inspector;
		SceneViewPanel m_sceneView;
		GameViewPanel m_gameView;
		ConsolePanel m_console;
		ContentBrowserPanel m_contentBrowser;
		LightingPanel m_lighting;
		RenderGraphPanel m_renderGraph;
		EditorPreferences m_preferences;
		ProjectSettingsWindow m_projectSettings;
		PreferencesWindow m_preferencesWindow{ m_preferences, m_console.clearOnPlay };
		UI::StatsPanel m_stats;
		bool m_showStats = false;
		bool m_showImGuiDemo = false;

		bool m_resetLayout = false;
		// Varsayılan düzenden sonra öne alınacak sekmeler: ImGui bir dock'ta en son ekleneni seçer; odaklanan pencere ise
		// kendi sekmesini öne alır. Her frame bir pencere (aynı frame'de yalnızca sonuncusu geçerli olur).
		std::vector<const char*> m_focusQueue;
		PendingAction m_pendingAction = PendingAction::None;
		UUID m_pendingScene = UUID::invalid();
		bool m_openUnsavedModal = false, m_openSaveAsModal = false, m_openSceneModal = false;
		PendingAction m_afterSaveAs = PendingAction::None;	// "Farklı kaydet"ten sonra devam edilecek işlem
		std::string m_saveAsName;
		std::string m_lastTitle;
		struct PrefabStage {
			std::unique_ptr<Scene> scene;
			UUID sceneAsset = UUID::invalid();
			CommandHistory history;
			std::vector<UUID> selection;
			EditorCamera camera;	// sahnenin kamerası: dönünce kaldığı yerden
		};
		std::optional<PrefabStage> m_prefabStage;
		// Örnekler en son hangi asset sürümüyle eşitlendi (prefab'lar değişince güncellenir).
		uint64_t m_prefabGeneration = 0;
		std::unique_ptr<EditorSelfTest> m_selfTest;
		static inline int s_exitCode = 0;
	};
}
