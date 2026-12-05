#pragma once
#include <Catalyst.h>

#include "ApiSwitchTest.h"
#include "DemoScene.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string>

// Motor geliştirme / test alanı; oyun kodu değil (oyun kodu scripts/ altındaki Behaviour'lar). Faz 7'deki editörün
// küçük bir provası: düzenlenen sahne + Play'de onun kopyası (roadmap ilke 6), aynı frame'de iki görünüm:
//   "Sahne": fly kamerası, debug çizimleriyle (F1: pencere / tam ekran)
//   "Oyun" : sahnenin kendi kamerası (primary)
// Sandbox hiçbir şey çizmez: sahneyi kurar, günceller ve SceneRenderer'a hangi kameradan çizeceğini söyler.
class SandboxLayer : public Catalyst::Layer {
public:
	SandboxLayer() : Layer("SandboxLayer") {}

	void onAttach() override;
	void onDetach() override;
	void onUpdate(Catalyst::Timestep ts) override;
	void onImGuiRender() override;
	void onEvent(Catalyst::Event& event) override;
private:
	static constexpr uint32_t StressGridSize = 100;	// 100 x 100 = 10.000 entity

	Catalyst::Scene& getActiveScene();
	void setPlaying(bool playing);
	void toggleStressTest();
	void changeModel(const char* path);
	void saveScene();
	void loadScene();
	void rebuildScene();
	void resetCamera();
	void handleHotkeys(Catalyst::Application& app, Catalyst::RHI::Device& device);
	void addSceneViewGizmos(Catalyst::Scene& scene);
	void renderViews(Catalyst::RHI::Device& device, Catalyst::Scene& scene);

	void drawMenuBar();
	void drawDockSpace();
	void drawSceneView();
	void drawGameView();
	void drawSceneSettings();

	std::unique_ptr<Catalyst::SceneRenderer> m_renderer;
	std::string m_modelPath = Demo::Models[0].path;
	std::unique_ptr<Catalyst::Scene> m_editScene;		// düzenlenen sahne (script'ler çalışmaz)
	std::unique_ptr<Catalyst::Scene> m_runtimeScene;	// Play'deyken düzenlenen sahnenin kopyası
	std::unique_ptr<Catalyst::Scene> m_stressScene;		// stres testi açıkken gösterilen sahne
	ApiSwitchTest m_apiSwitchTest;

	Catalyst::RenderTarget m_sceneDisplay;	// Scene görünümünün son görüntüsü (pencere modunda ImGui'de gösterilen)
	Catalyst::RenderTarget m_gameDisplay;
	uint32_t m_sceneWidth = 0, m_sceneHeight = 0;
	float getSceneAspectRatio() const { return m_sceneHeight > 0 ? static_cast<float>(m_sceneWidth) / static_cast<float>(m_sceneHeight) : 1.0f; }
	Catalyst::FlyCamera m_camera;
	Catalyst::Camera m_cameraSettings;		// Scene görünümünün kamerası (fly kamera)

	Catalyst::UI::StatsPanel m_statsPanel;
	Catalyst::UI::LogConsolePanel m_logPanel;
	Catalyst::UI::SceneHierarchyPanel m_hierarchyPanel;

	bool m_showUI = true;
	bool m_showSceneInWindow = true;
	bool m_showStats = true, m_showLog = true, m_showShaders = true, m_showRenderSettings = true, m_showSceneSettings = true;
	bool m_showHierarchy = true, m_showGameView = true, m_showDemo = false;
	bool m_resetLayout = false;
	bool m_sceneViewHovered = false;
	bool m_gameViewVisible = false;
	Catalyst::Vector2 m_sceneViewSize, m_gameViewSize;

	bool m_showGrid = true;
	bool m_showGameCamera = true;
	bool m_showSelectionBounds = true;
	std::optional<glm::mat4> m_frozenFrustum;

	double m_stressAccumulatedMs = 0.0;
	uint32_t m_stressFrames = 0;
	// --log-frame-stats: frame istatistikleri (aşamalarıyla) iki saniyede bir log'a; performans ölçüm betikleri için.
	bool m_logFrameStats = false;
	float m_frameStatsLogTimer = 0.0f;
};
