#include "SandboxLayer.h"

#include <imgui/imgui_internal.h>	// DockBuilder (varsayılan pencere düzeni)

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

using namespace Catalyst;

void SandboxLayer::onAttach() {
	CATALYST_INFO("SandboxLayer: P: oynat/durdur | sağ tık + WASD/QE: kamera, tekerlek: hız | F1: sahne penceresi/tam ekran, "
		"F2: arayüz, F3: başlık istatistikleri, F5: cihazı yeniden oluştur, F6: OpenGL <-> Vulkan, Shift+F6: API değiştirme testi, "
		"F11: tam ekran, G: ızgara, F: frustum'u dondur, B: stres testi, V: vsync, Ctrl+S: sahneyi kaydet, Esc: çıkış");
	Application& app = Application::get();
	RHI::Device& device = app.getGraphicsDevice();

	m_renderer = std::make_unique<SceneRenderer>(device, app.getAssetManager());
	const RenderTarget::Desc hdr{ .colorFormat = SceneRenderer::ColorFormat, .depthFormat = SceneRenderer::DepthFormat };
	const RenderTarget::Desc display{ .colorFormat = RHI::Format::R8G8B8A8_UNorm, .depthFormat = RHI::Format::Unknown };
	m_sceneTarget = RenderTarget({ hdr.colorFormat, hdr.depthFormat, "SceneView" });
	m_sceneDisplay = RenderTarget({ display.colorFormat, display.depthFormat, "SceneView.Display" });
	m_gameTarget = RenderTarget({ hdr.colorFormat, hdr.depthFormat, "GameView" });
	m_gameDisplay = RenderTarget({ display.colorFormat, display.depthFormat, "GameView.Display" });

	// Kayıtlı sahne varsa o açılır (roadmap 6: sahne dosyası); yoksa koddan kurulup kaydedilir.
	loadScene();
	resetCamera();
	// Demo açılışta oynar (script'ler çalışsın); P ile durdurulup düzenlenen sahneye dönülür.
	setPlaying(true);

	m_apiSwitchTest.startFromCommandLine(app.getSpecification().commandLineArgs);
	const ApplicationCommandLineArgs& args = app.getSpecification().commandLineArgs;
	for (int i = 1; i < args.count; ++i)
		m_logFrameStats |= std::string_view(args[i]) == "--log-frame-stats";
}

void SandboxLayer::onDetach() {
	RHI::Device& device = Application::get().getGraphicsDevice();
	// Sahneler, gösterdikleri mesh/materyallerden önce.
	m_runtimeScene.reset();
	m_stressScene.reset();
	m_editScene.reset();
	for (RenderTarget* target : { &m_sceneTarget, &m_sceneDisplay, &m_gameTarget, &m_gameDisplay })
		target->destroy(device);
	m_renderer.reset();
	CATALYST_INFO("SandboxLayer çıkarıldı.");
}

Scene& SandboxLayer::getActiveScene() {
	if (m_stressScene)
		return *m_stressScene;
	return m_runtimeScene ? *m_runtimeScene : *m_editScene;
}

void SandboxLayer::setPlaying(bool playing) {
	if (playing == static_cast<bool>(m_runtimeScene))
		return;
	// Seçim, oynatma/durdurma boyunca aynı entity'de (UUID ile) kalsın.
	const Entity selected = m_hierarchyPanel.getSelection();
	const UUID selectedID = selected ? selected.getID() : UUID::invalid();
	if (playing) {
		// Play: düzenlenen sahnenin kopyası çalışır; oyundaki değişiklikler Stop'ta atılır (Unity'deki gibi).
		m_runtimeScene = SceneHost::copy(*m_editScene);
		m_runtimeScene->setName("Demo (oynatılıyor)");
		CATALYST_INFO("Oynatılıyor: sahnenin bir kopyası çalışıyor.");
	}
	else {
		m_runtimeScene.reset();
		CATALYST_INFO("Durduruldu: düzenlenen sahneye dönüldü (oyundaki değişiklikler atıldı).");
	}
	m_hierarchyPanel.setSelection(selectedID.isValid() ? getActiveScene().findByID(selectedID) : Entity());
}

void SandboxLayer::toggleStressTest() {
	if (m_stressScene) {
		m_stressScene.reset();
		CATALYST_INFO("Stres testi kapalı.");
	}
	else {
		m_stressScene = std::make_unique<Scene>("Stres testi");
		Demo::buildStressScene(*m_stressScene, StressGridSize);
		CATALYST_INFO("Stres testi açık: {0} entity", m_stressScene->getEntityCount());
	}
	m_stressAccumulatedMs = 0.0;
	m_stressFrames = 0;
	m_hierarchyPanel.setSelection({});
}

void SandboxLayer::changeModel(const char* path) {
	// Yalnızca düzenlenirken (oyun düzenlenen sahnenin kopyasında çalışır).
	if (m_runtimeScene)
		return;
	if (Entity old = m_editScene->findByName("Model"))
		m_editScene->destroy(old);
	m_hierarchyPanel.setSelection({});
	m_modelPath = path;
	Demo::addModel(*m_editScene, Application::get().getAssetManager(), path);
}

void SandboxLayer::saveScene() {
	std::string error;
	const std::filesystem::path path = FileSystem::resolve(Demo::ScenePath);
	if (SceneSerializer::save(*m_editScene, path, &error))
		CATALYST_INFO("Sahne kaydedildi: {0}", path.string());
	else
		CATALYST_ERROR("Sahne kaydedilemedi ({0}): {1}", path.string(), error);
}

void SandboxLayer::loadScene() {
	setPlaying(false);
	std::string error;
	const std::filesystem::path path = FileSystem::resolve(Demo::ScenePath);
	std::unique_ptr<Scene> scene = FileSystem::exists(Demo::ScenePath) ? SceneSerializer::load(path, &error) : nullptr;
	if (scene) {
		m_editScene = std::move(scene);
		CATALYST_INFO("Sahne açıldı: {0} ({1} entity)", path.string(), m_editScene->getEntityCount());
	}
	else {
		if (!error.empty())
			CATALYST_ERROR("Sahne açılamadı ({0}): {1}; koddan kuruluyor.", path.string(), error);
		rebuildScene();
		saveScene();
	}
	m_hierarchyPanel.setSelection({});
	// Demo açılınca oynar (script'ler çalışsın); P ile durdurulup düzenlenen sahneye dönülür.
	setPlaying(true);
}

void SandboxLayer::rebuildScene() {
	setPlaying(false);
	m_editScene = std::make_unique<Scene>("Demo");
	Demo::buildScene(*m_editScene, Application::get().getAssetManager(), m_modelPath.c_str());
	m_hierarchyPanel.setSelection({});
}

void SandboxLayer::resetCamera() {
	m_camera.lookAt({ 0.0f, 2.2f, 6.5f }, { 0.0f, 0.8f, -1.0f });
	m_camera.moveSpeed = 4.0f;
}

void SandboxLayer::onUpdate(Timestep ts) {
	CATALYST_PROFILE_FUNCTION();
	Application& app = Application::get();
	RHI::Device& device = app.getGraphicsDevice();
	handleHotkeys(app, device);
	m_apiSwitchTest.update(app);
	if (m_logFrameStats && (m_frameStatsLogTimer += ts.getSeconds()) >= 2.0f) {
		m_frameStatsLogTimer = 0.0f;
		const FrameStats& frame = getFrameStats();
		CATALYST_INFO("Frame istatistiği ({0}): {1:.0f} FPS, {2:.3f} ms | CPU {3:.3f} ms, GPU bekleme {4:.3f} ms, gönderme {5:.3f} ms",
			m_stressScene ? "stres" : "normal", frame.fps, frame.averageFrameTimeMs, frame.cpuMs, frame.waitMs, frame.submitMs);
	}

	// Scene görünümünün kamerası: görünüm fare altındayken (tam ekranda ImGui fareyi kullanmıyorken) sağ tıkla başlar.
	const bool sceneInWindow = m_showSceneInWindow && m_showUI;
	m_camera.update(ts, sceneInWindow ? m_sceneViewHovered : !ImGui::GetIO().WantCaptureMouse);

	// Sahnenin güncellemesi: Play'de script'ler, düzenlerken yalnızca transform'lar.
	Scene& scene = getActiveScene();
	if (m_runtimeScene && &scene == m_runtimeScene.get())
		SceneHost::updateRuntime(scene, ts);
	else
		SceneHost::updateEditor(scene, ts);

	addSceneViewGizmos(scene);
	renderViews(device, scene);
}

void SandboxLayer::renderViews(RHI::Device& device, Scene& scene) {
	RHI::CommandList& cmd = device.getCommandList();
	Window& window = Application::get().getWindow();
	const bool sceneInWindow = m_showSceneInWindow && m_showUI;

	// Scene görünümü. Hedef boyutu: pencere modunda görünümün (bir önceki frame'deki) boyutu, değilse ekranın kendisi.
	uint32_t width = window.getFramebufferWidth(), height = window.getFramebufferHeight();
	if (sceneInWindow && m_sceneViewSize.x >= 1.0f && m_sceneViewSize.y >= 1.0f) {
		width = static_cast<uint32_t>(m_sceneViewSize.x);
		height = static_cast<uint32_t>(m_sceneViewSize.y);
	}
	m_sceneTarget.resize(device, width, height);
	const auto start = std::chrono::steady_clock::now();
	m_renderer->render(cmd, scene, RenderView::create(m_sceneTarget, m_cameraSettings, m_camera.transform));
	if (m_stressScene) {
		m_stressAccumulatedMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (++m_stressFrames == 200) {
			const double perFrameMs = m_stressAccumulatedMs / m_stressFrames;
			const SceneRenderStats& stats = m_renderer->getLastStats();
			CATALYST_INFO("Stres testi: {0} entity, {1} çizim, {2} kırpıldı; render (extract + sıralama + kayıt) {3:.3f} ms/frame ({4:.3f} µs/çizim)",
				scene.getEntityCount(), stats.drawCalls, stats.culled, perFrameMs, perFrameMs * 1000.0 / std::max(stats.drawCalls, 1u));
			m_stressAccumulatedMs = 0.0;
			m_stressFrames = 0;
		}
	}
	if (sceneInWindow) {
		m_sceneDisplay.resize(device, width, height);
		m_renderer->composite(cmd, m_sceneTarget.getColor(), m_sceneDisplay.getColor());
	}
	else {
		m_renderer->composite(cmd, m_sceneTarget.getColor());	// swapchain'e; ImGui (açıksa) üstüne çizilir
	}

	// Game görünümü: sahnenin kendi kamerasından, debug çizimleri olmadan (aynı frame'de ikinci RenderView).
	const Entity mainCamera = SceneHost::findMainCamera(scene);
	if (m_showUI && m_gameViewVisible && mainCamera && m_gameViewSize.x >= 1.0f && m_gameViewSize.y >= 1.0f) {
		const uint32_t gameWidth = static_cast<uint32_t>(m_gameViewSize.x), gameHeight = static_cast<uint32_t>(m_gameViewSize.y);
		m_gameTarget.resize(device, gameWidth, gameHeight);
		m_gameDisplay.resize(device, gameWidth, gameHeight);
		RenderView view = RenderView::fromEntity(m_gameTarget, mainCamera);
		view.debugDraw = false;
		m_renderer->render(cmd, scene, view);
		m_renderer->composite(cmd, m_gameTarget.getColor(), m_gameDisplay.getColor());
	}
}

void SandboxLayer::addSceneViewGizmos(Scene& scene) {
	if (m_showGrid)
		DebugDraw::grid({ 0.0f, 0.002f, 0.0f }, 24.0f, 1.0f, { 0.25f, 0.25f, 0.28f, 0.6f }, 4);
	DebugDraw::axes(Transform{}, 1.0f);

	// Işıklar: directional'ın yönü, nokta/spot'ların yeri.
	for (Entity entity : scene.findEntitiesWith<Light>()) {
		if (!entity.isActiveInHierarchy())
			continue;
		const Light& light = *entity.getComponent<Light>();
		const Transform& transform = entity.getTransform();
		const glm::vec3 position = toGlm(transform.getWorldPosition()), direction = toGlm(transform.forward());
		const glm::vec4 color = toGlm(light.color);
		if (light.type == LightType::Directional) {
			DebugDraw::arrow(position - direction * 1.2f, position + direction * 1.2f, { 1.0f, 0.85f, 0.2f, 1.0f });
			DebugDraw::sphere(position - direction * 1.2f, 0.15f, { 1.0f, 0.85f, 0.2f, 1.0f }, 16);
		}
		else if (light.type == LightType::Spot) {
			DebugDraw::arrow(position, position + direction * 1.0f, color);
		}
	}

	// Oyun kamerasının görüş hacmi (uzak düzlem kısaltılır ki sahnenin içinde kalsın).
	if (m_showGameCamera && !m_stressScene) {
		if (const Entity mainCamera = SceneHost::findMainCamera(scene)) {
			Camera camera = *mainCamera.getComponent<Camera>();
			camera.farClip = std::min(camera.farClip, 3.0f);
			const float aspect = m_gameTarget.isValid() ? m_gameTarget.getAspectRatio() : 16.0f / 9.0f;
			const Transform& transform = mainCamera.getTransform();
			DebugDraw::frustum(toGlm(camera.getProjectionMatrix(aspect)) * makeViewMatrix(toGlm(transform.getWorldPosition()), toGlm(transform.getWorldRotation())),
				{ 0.9f, 0.9f, 0.9f, 0.8f });
		}
	}
	if (m_frozenFrustum)
		DebugDraw::frustum(*m_frozenFrustum, { 1.0f, 0.4f, 0.9f, 1.0f });

	// Seçili entity: eksenleri ve (çocuklarıyla) çizilen parçalarının sınırları.
	const Entity selected = m_hierarchyPanel.getSelection();
	if (selected && selected.getScene() == &scene) {
		DebugDraw::axes(selected.getTransform(), 0.6f);
		if (m_showSelectionBounds) {
			std::vector<Entity> stack{ selected };
			while (!stack.empty()) {
				const Entity entity = stack.back();
				stack.pop_back();
				const MeshRenderer* renderer = entity.getComponent<MeshRenderer>();
				const GpuMesh* mesh = renderer ? Application::get().getAssetManager().getMesh(renderer->mesh.getID()) : nullptr;
				if (mesh && mesh->bounds.isValid()) {
					const AABB bounds = mesh->bounds.transformed(toGlm(entity.getTransform().getWorldMatrix()));
					DebugDraw::box(bounds.getCenter(), bounds.getExtents(), { 0.2f, 1.0f, 0.6f, 1.0f });
				}
				for (Entity child : entity.getChildren())
					stack.push_back(child);
			}
		}
	}
}

void SandboxLayer::onImGuiRender() {
	if (!m_showUI)
		return;
	RHI::Device& device = Application::get().getGraphicsDevice();
	drawMenuBar();
	drawDockSpace();

	if (m_showSceneInWindow)
		drawSceneView();
	else
		m_sceneViewHovered = false;
	if (m_showGameView)
		drawGameView();
	else
		m_gameViewVisible = false;

	if (m_showHierarchy) m_hierarchyPanel.draw(getActiveScene(), &m_showHierarchy);
	if (m_showStats) m_statsPanel.draw(device, &m_showStats);
	if (m_showLog) m_logPanel.draw(&m_showLog);
	if (m_showShaders) UI::drawShaderPanel(device, &m_showShaders);
	if (m_showRenderSettings)
		UI::drawRenderSettingsPanel(m_renderer->getSettings(), getActiveScene().getEnvironment(), &m_renderer->getLastStats(), &m_showRenderSettings);
	if (m_showSceneSettings) drawSceneSettings();
	if (m_showDemo) ImGui::ShowDemoWindow(&m_showDemo);
}

void SandboxLayer::onEvent(Event& event) {
	if (event.getEventType() == EventType::GraphicsDeviceRecreated) {
		// Bütün handle'larımız geçerli. Primitive'ler, materyaller ve küçük texture'lar RHI'nin tuttuğu kopyadan geri
		// geldi; render target'lar her frame yeniden çiziliyor. Modelin büyük verisi (OwnerReuploads) dosyadan gelir.
		CATALYST_INFO("{0}", event.toString());
		m_apiSwitchTest.onDeviceRecreated();
	}
}

void SandboxLayer::handleHotkeys(Application& app, RHI::Device& device) {
	// Bir metin kutusuna yazılırken kısayollar çalışmasın.
	if (ImGui::GetIO().WantTextInput)
		return;
	Window& window = app.getWindow();
	if (Input::isKeyDown(Key::Escape))
		app.close();
	if (Input::isKeyDown(Key::F1))
		m_showSceneInWindow = !m_showSceneInWindow;
	if (Input::isKeyDown(Key::F2))
		m_showUI = !m_showUI;
	if (Input::isKeyDown(Key::F3))
		window.setShowFrameStats(!window.isShowingFrameStats());
	if (Input::isKeyDown(Key::F11))
		window.setFullscreen(!window.isFullscreen());
	if (Input::isKeyDown(Key::V)) {
		device.setVSync(!device.isVSync());
		CATALYST_INFO("VSync {0}", device.isVSync() ? "açık" : "kapalı");
	}
	// Çalışırken grafik cihazı değişimi: F5 aynı API ile yeniden kurar, F6 OpenGL <-> Vulkan, Shift+F6 stres testi.
	if (Input::isKeyDown(Key::F5))
		app.recreateGraphicsDevice();
	if (Input::isKeyDown(Key::F6)) {
		if (Input::isKeyHeld(Key::LeftShift) || Input::isKeyHeld(Key::RightShift))
			m_apiSwitchTest.start(20, false);
		else
			app.requestGraphicsAPI(ApiSwitchTest::otherAPI(app.getGraphicsAPI()));
	}
	if (m_camera.isControlling())	// WASD/QE kamerayla çakışmasın
		return;
	if (Input::isKeyDown(Key::P))
		setPlaying(!m_runtimeScene);
	if (Input::isKeyDown(Key::S) && (Input::isKeyHeld(Key::LeftControl) || Input::isKeyHeld(Key::RightControl)))
		saveScene();
	if (Input::isKeyDown(Key::G))
		m_showGrid = !m_showGrid;
	if (Input::isKeyDown(Key::F)) {
		if (m_frozenFrustum) {
			m_frozenFrustum.reset();
		}
		else {
			Camera camera = m_cameraSettings;
			camera.farClip = 8.0f;
			m_frozenFrustum = toGlm(camera.getProjectionMatrix(m_sceneTarget.getAspectRatio()))
				* makeViewMatrix(toGlm(m_camera.transform.position), toGlm(m_camera.transform.rotation));
		}
	}
	if (Input::isKeyDown(Key::B))
		toggleStressTest();
}

// --- Arayüz ---

void SandboxLayer::drawMenuBar() {
	const bool playing = m_runtimeScene != nullptr;
	// Oynatılırken menü çubuğu renk tonuyla belli olsun (roadmap 7.5).
	if (playing)
		ImGui::PushStyleColor(ImGuiCol_MenuBarBg, ImVec4(0.16f, 0.30f, 0.45f, 1.0f));
	const bool open = ImGui::BeginMainMenuBar();
	if (playing)
		ImGui::PopStyleColor();
	if (!open)
		return;
	if (ImGui::MenuItem(playing ? "Durdur (P)" : "Oynat (P)"))
		setPlaying(!playing);
	if (ImGui::BeginMenu("Sahne")) {
		if (ImGui::MenuItem("Kaydet", "Ctrl+S"))
			saveScene();
		if (ImGui::MenuItem("Diskten yeniden aç"))
			loadScene();
		if (ImGui::MenuItem("Koddan yeniden kur"))
			rebuildScene();
		ImGui::Separator();
		ImGui::TextDisabled("%s", Demo::ScenePath);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Görünüm")) {
		ImGui::MenuItem("Sahne penceresi", "F1", &m_showSceneInWindow);
		ImGui::MenuItem("Oyun", nullptr, &m_showGameView);
		ImGui::MenuItem("Hiyerarşi", nullptr, &m_showHierarchy);
		ImGui::MenuItem("İstatistikler", nullptr, &m_showStats);
		ImGui::MenuItem("Log", nullptr, &m_showLog);
		ImGui::MenuItem("Shader'lar", nullptr, &m_showShaders);
		ImGui::MenuItem("Render ayarları", nullptr, &m_showRenderSettings);
		ImGui::MenuItem("Sahne ayarları", nullptr, &m_showSceneSettings);
		ImGui::Separator();
		ImGui::MenuItem("ImGui demo penceresi", nullptr, &m_showDemo);
		if (ImGui::MenuItem("Pencere düzenini sıfırla"))
			m_resetLayout = true;
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Grafik")) {
		Application& app = Application::get();
		for (GraphicsAPI api : { GraphicsAPI::OpenGL, GraphicsAPI::Vulkan }) {
			if (ImGui::MenuItem(toString(api), nullptr, app.getGraphicsAPI() == api, RHI::Device::isSupported(api)) && app.getGraphicsAPI() != api)
				app.requestGraphicsAPI(api);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Cihazı yeniden oluştur", "F5"))
			app.recreateGraphicsDevice();
		if (ImGui::MenuItem("Diğer API'ye geç", "F6"))
			app.requestGraphicsAPI(ApiSwitchTest::otherAPI(app.getGraphicsAPI()));
		if (ImGui::MenuItem("API değiştirme testi (20 geçiş)", "Shift+F6", m_apiSwitchTest.isActive()))
			m_apiSwitchTest.start(20, false);
		ImGui::EndMenu();
	}
	ImGui::TextDisabled("  %s  |  sağ tık + WASD: kamera  |  F1: sahne penceresi / tam ekran  |  F2: arayüzü gizle",
		m_stressScene ? "stres testi" : (playing ? "oynatılıyor" : "düzenleniyor"));
	ImGui::EndMainMenuBar();
}

void SandboxLayer::drawDockSpace() {
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const ImGuiID dockspace = ImGui::GetID("SandboxDockSpace.Scene");
	// İlk açılışta (imgui.ini'de bu düzen yokken) ve istenince varsayılan düzen kurulur.
	const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
	if (m_resetLayout || !node || node->IsEmpty()) {
		m_resetLayout = false;
		ImGui::DockBuilderRemoveNode(dockspace);
		ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
		ImGuiID center = dockspace;
		ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.30f, nullptr, &center);
		const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.26f, nullptr, &center);
		ImGuiID rightMiddle = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.62f, nullptr, &right);
		const ImGuiID rightBottom = ImGui::DockBuilderSplitNode(rightMiddle, ImGuiDir_Down, 0.45f, nullptr, &rightMiddle);
		ImGui::DockBuilderDockWindow("Sahne", center);
		ImGui::DockBuilderDockWindow("Log", bottom);
		ImGui::DockBuilderDockWindow("Shader'lar", bottom);
		ImGui::DockBuilderDockWindow("Oyun", right);
		ImGui::DockBuilderDockWindow("Hiyerarşi", rightMiddle);
		ImGui::DockBuilderDockWindow("Sahne Ayarları", rightBottom);
		ImGui::DockBuilderDockWindow("Render Ayarları", rightBottom);
		ImGui::DockBuilderDockWindow("İstatistikler", rightBottom);
		ImGui::DockBuilderFinish(dockspace);
	}
	// Tam ekran modunda orta bölge saydam: arkadaki sahne görünür.
	const ImGuiDockNodeFlags flags = m_showSceneInWindow ? ImGuiDockNodeFlags_None : ImGuiDockNodeFlags_PassthruCentralNode;
	ImGui::DockSpaceOverViewport(dockspace, viewport, flags);
}

void SandboxLayer::drawSceneView() {
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
	const bool visible = ImGui::Begin("Sahne", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar();
	m_sceneViewHovered = false;
	if (visible) {
		// Hedef piksel boyutu: pencerenin içi x framebuffer ölçeği (yüksek DPI). Bir sonraki frame bu boyutta çizilir.
		const ImVec2 available = ImGui::GetContentRegionAvail();
		const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
		m_sceneViewSize = { std::floor(available.x * scale.x), std::floor(available.y * scale.y) };
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		if (m_sceneDisplay.isValid() && available.x > 0.0f && available.y > 0.0f)
			ImGui::Image(UI::textureRef(m_sceneDisplay.getColor()), available);
		m_sceneViewHovered = ImGui::IsItemHovered();
		const std::string info = std::format("{}x{}  |  kamera hızı {:.1f}  |  {}", m_sceneTarget.getWidth(), m_sceneTarget.getHeight(),
			m_camera.moveSpeed, m_camera.isControlling() ? "kontrol ediliyor" : "sağ tık: kamera");
		ImGui::GetWindowDrawList()->AddText({ origin.x + 8.0f, origin.y + 6.0f }, IM_COL32(255, 255, 255, 200), info.c_str());
	}
	ImGui::End();
}

void SandboxLayer::drawGameView() {
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
	m_gameViewVisible = ImGui::Begin("Oyun", &m_showGameView, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar();
	if (m_gameViewVisible) {
		const ImVec2 available = ImGui::GetContentRegionAvail();
		const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
		m_gameViewSize = { std::floor(available.x * scale.x), std::floor(available.y * scale.y) };
		if (!SceneHost::findMainCamera(getActiveScene()))
			ImGui::TextDisabled("  Sahnede aktif bir kamera yok.");
		else if (m_gameDisplay.isValid() && available.x > 0.0f && available.y > 0.0f)
			ImGui::Image(UI::textureRef(m_gameDisplay.getColor()), available);
	}
	ImGui::End();
}

void SandboxLayer::drawSceneSettings() {
	if (!ImGui::Begin("Sahne Ayarları", &m_showSceneSettings)) {
		ImGui::End();
		return;
	}
	ImGui::SeparatorText("Model");
	AssetManager& assets = Application::get().getAssetManager();
	const std::vector<Demo::ModelEntry> models = Demo::getAvailableModels(assets);
	if (!models.empty()) {
		const auto current = std::find_if(models.begin(), models.end(), [&](const Demo::ModelEntry& entry) { return m_modelPath == entry.path; });
		ImGui::BeginDisabled(m_runtimeScene != nullptr);
		if (ImGui::BeginCombo("glTF", current != models.end() ? current->name : "-")) {
			for (const Demo::ModelEntry& entry : models) {
				if (ImGui::Selectable(entry.name, m_modelPath == entry.path) && m_modelPath != entry.path)
					changeModel(entry.path);
			}
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		if (m_runtimeScene)
			ImGui::TextDisabled("Model değiştirmek için durdurun (P).");
		if (const ModelAsset* model = assets.getModel(assets.findByPath(m_modelPath)))
			ImGui::TextDisabled("%zu mesh, %zu örnek, %zu materyal", model->meshes.size(), model->instances.size(), model->materials.size());
	}

	ImGui::SeparatorText("Scene görünümünün kamerası");
	ImGui::SliderFloat("FOV", &m_cameraSettings.fieldOfView, 20.0f, 110.0f, "%.0f°");
	ImGui::DragFloatRange2("Yakın / uzak", &m_cameraSettings.nearClip, &m_cameraSettings.farClip, 0.05f, 0.01f, 5000.0f, "%.2f", "%.0f",
		ImGuiSliderFlags_Logarithmic);
	ImGui::SliderFloat("Hız", &m_camera.moveSpeed, 0.1f, 50.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
	const Vector3& position = m_camera.transform.position;
	ImGui::TextDisabled("konum (%.2f, %.2f, %.2f)  yaw %.0f°  pitch %.0f°", position.x, position.y, position.z, m_camera.getYaw(), m_camera.getPitch());
	if (ImGui::Button("Kamerayı sıfırla"))
		resetCamera();

	ImGui::SeparatorText("Debug çizimi");
	ImGui::Checkbox("Izgara (G)", &m_showGrid);
	ImGui::SameLine();
	ImGui::Checkbox("Oyun kamerası", &m_showGameCamera);
	ImGui::SameLine();
	ImGui::Checkbox("Seçimin sınırları", &m_showSelectionBounds);
	bool frozen = m_frozenFrustum.has_value();
	if (ImGui::Checkbox("Frustum'u dondur (F)", &frozen)) {
		if (!frozen)
			m_frozenFrustum.reset();
		else
			m_frozenFrustum = toGlm(m_cameraSettings.getProjectionMatrix(m_sceneTarget.getAspectRatio()))
				* makeViewMatrix(toGlm(m_camera.transform.position), toGlm(m_camera.transform.rotation));
	}
	bool stress = m_stressScene != nullptr;
	if (ImGui::Checkbox("Stres testi: 10.000 entity (B)", &stress))
		toggleStressTest();
	ImGui::End();
}
