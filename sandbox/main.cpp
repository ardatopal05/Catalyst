#include <Catalyst.h>

#include "RenderTests.h"

#include <imgui/imgui_internal.h>	// DockBuilder (varsayılan pencere düzeni)

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Catalyst;

// Motor geliştirme / test alanı. Kullanıcının son modeli değil (o Faz 5'te Behaviour olacak).
//
// Faz 3 demosu: glTF modeli ve primitive'ler texture + Blinn-Phong ile, fly kamerayla geziniliyor. Sahne her zaman
// offscreen bir hedefe çiziliyor; sonuç ya bir ImGui penceresinde ("Sahne") ya da tam ekran gösteriliyor (F1).
class SandboxLayer : public Layer {
public:
	SandboxLayer() : Layer("SandboxLayer") {}

	void onAttach() override {
		CATALYST_INFO("SandboxLayer: sağ tık + WASD/QE: kamera, tekerlek: hız | F1: sahne penceresi/tam ekran, F2: arayüz, "
			"F3: başlık istatistikleri, F5: cihazı yeniden oluştur, F6: OpenGL <-> Vulkan, Shift+F6: API değiştirme testi, "
			"F11: tam ekran, G: ızgara, F: frustum'u dondur, B: stres testi, V: vsync, Esc: çıkış");
		RHI::Device& device = Application::get().getGraphicsDevice();

		m_renderer = std::make_unique<SceneRenderer>(device);
		m_sceneTarget = RenderTarget({ .colorFormat = SceneRenderer::ColorFormat, .depthFormat = SceneRenderer::DepthFormat, .name = "SceneView" });
		m_displayTarget = RenderTarget({ .colorFormat = RHI::Format::R8G8B8A8_UNorm, .depthFormat = RHI::Format::Unknown, .name = "SceneDisplay" });

		// Primitive'ler ve materyalleri
		m_plane = Mesh::create(device, Primitives::plane(24.0f, 1, 12.0f), "Plane");
		m_cube = Mesh::create(device, Primitives::cube(), "Cube");
		m_sphere = Mesh::create(device, Primitives::sphere(), "Sphere");
		m_capsule = Mesh::create(device, Primitives::capsule(0.35f, 1.4f), "Capsule");
		m_groundTexture = TextureLoader::create(device, Image::createCheckerboard(256, 2, { 190, 190, 190, 255 }, { 140, 140, 140, 255 }),
			ColorSpace::SRGB, "GroundChecker");

		const MaterialDefaults& defaults = m_renderer->getMaterialDefaults();
		m_groundMaterial.create(device, defaults, { .specular = 0.08f, .shininess = 16.0f, .albedoMap = m_groundTexture }, "Ground");
		m_redMaterial.create(device, defaults, { .baseColor = { 0.75f, 0.12f, 0.08f, 1.0f }, .specular = 0.4f, .shininess = 24.0f }, "Red");
		m_blueMaterial.create(device, defaults, { .baseColor = { 0.08f, 0.25f, 0.8f, 1.0f }, .specular = 0.9f, .shininess = 96.0f }, "Blue");
		m_greenMaterial.create(device, defaults, { .baseColor = { 0.15f, 0.6f, 0.2f, 1.0f }, .specular = 0.3f, .shininess = 32.0f }, "Green");
		// Bulunamayan texture yerine kullanılan magenta/siyah damalı texture'ın görünür örneği.
		m_missingMaterial.create(device, defaults, { .specular = 0.2f, .albedoMap = m_renderer->getMissingTexture() }, "Missing");

		// Modeller: depodaki CC0 Lantern; DamagedHelmet (lisansı yüzünden depoda değil) varsa o da listelenir.
		for (const ModelEntry& entry : AvailableModels) {
			if (FileSystem::exists(entry.path))
				m_models.push_back(entry);
		}
		if (m_models.empty())
			CATALYST_WARN("Hiç glTF modeli bulunamadı (sandbox/assets/models); yalnızca primitive'ler çizilecek.");
		else
			loadModel(m_models.size() - 1);	// varsa DamagedHelmet (roadmap'teki bitti kriterinin modeli)

		resetCamera();

		// --api-switch-test=N: N kez API değiştirir, sonucu log'lar ve uygulamayı kapatır (roadmap 4 stres testi).
		const ApplicationCommandLineArgs& args = Application::get().getSpecification().commandLineArgs;
		for (int i = 1; i < args.count; ++i) {
			const std::string_view argument = args[i] ? args[i] : "";
			constexpr std::string_view prefix = "--api-switch-test=";
			if (argument.starts_with(prefix))
				startApiSwitchTest(static_cast<uint32_t>(std::max(1, std::atoi(argument.substr(prefix.size()).data()))), true);
		}
	}

	void onDetach() override {
		RHI::Device& device = Application::get().getGraphicsDevice();
		m_model.destroy(device);
		for (Material* material : { &m_groundMaterial, &m_redMaterial, &m_blueMaterial, &m_greenMaterial, &m_missingMaterial })
			material->destroy(device);
		for (Mesh* mesh : { &m_plane, &m_cube, &m_sphere, &m_capsule })
			mesh->destroy(device);
		device.destroyTexture(m_groundTexture);
		m_displayTarget.destroy(device);
		m_sceneTarget.destroy(device);
		m_renderer.reset();
		CATALYST_INFO("SandboxLayer çıkarıldı.");
	}

	void onUpdate(Timestep ts) override {
		CATALYST_PROFILE_FUNCTION();
		Application& app = Application::get();
		RHI::Device& device = app.getGraphicsDevice();
		handleHotkeys(app, device);
		updateApiSwitchTest(app);

		// Kamera: sahne penceresi fare altındayken (tam ekran modunda ImGui fareyi kullanmıyorken) sağ tıkla başlar.
		const bool cameraInput = m_showSceneInWindow && m_showUI ? m_viewportHovered : !ImGui::GetIO().WantCaptureMouse;
		m_camera.update(ts, cameraInput);
		if (m_autoRotate)
			m_modelYaw = std::fmod(m_modelYaw + ts * 20.0f, 360.0f);

		addDebugShapes();

		// Hedef boyutu: pencere modunda sahne penceresinin (bir önceki frame'deki) boyutu, değilse ekranın kendisi.
		Window& window = app.getWindow();
		uint32_t width = window.getFramebufferWidth(), height = window.getFramebufferHeight();
		const bool inWindow = m_showSceneInWindow && m_showUI;
		if (inWindow && m_viewportSize.x >= 1.0f && m_viewportSize.y >= 1.0f) {
			width = static_cast<uint32_t>(m_viewportSize.x);
			height = static_cast<uint32_t>(m_viewportSize.y);
		}
		if (m_sceneTarget.resize(device, width, height))
			CATALYST_TRACE("Sahne hedefi yeniden oluşturuldu: {0}x{1}", width, height);

		RHI::CommandList& cmd = device.getCommandList();
		m_renderer->beginScene(cmd, m_sceneTarget, m_cameraData, m_camera.transform, m_environment);
		drawScene();
		m_renderer->endScene();

		if (inWindow) {
			m_displayTarget.resize(device, width, height);
			m_renderer->composite(cmd, m_sceneTarget.getColor(), m_displayTarget.getColor());
		}
		else {
			m_renderer->composite(cmd, m_sceneTarget.getColor());	// swapchain'e; ImGui (açıksa) üstüne çizilir
		}
	}

	void onImGuiRender() override {
		if (!m_showUI)
			return;
		RHI::Device& device = Application::get().getGraphicsDevice();

		drawMenuBar();
		drawDockSpace();

		if (m_showSceneInWindow)
			drawViewport();
		else
			m_viewportHovered = false;

		if (m_showStats) m_statsPanel.draw(device, &m_showStats);
		if (m_showLog) m_logPanel.draw(&m_showLog);
		if (m_showShaders) UI::drawShaderPanel(device, &m_showShaders);
		if (m_showRenderSettings) UI::drawRenderSettingsPanel(m_renderer->getSettings(), m_environment, &m_showRenderSettings);
		if (m_showSceneSettings) drawSceneSettings();
		if (m_showDemo) ImGui::ShowDemoWindow(&m_showDemo);
	}

	void onEvent(Event& event) override {
		if (event.getEventType() == EventType::GraphicsDeviceRecreated) {
			// Bütün handle'larımız geçerli. Primitive'ler, materyaller ve küçük texture'lar RHI'nin tuttuğu kopyadan geri
			// geldi; render target'lar her frame yeniden çiziliyor. Modelin büyük verisi (OwnerReuploads) dosyadan gelir.
			CATALYST_INFO("{0}", event.toString());
			m_model.reupload(Application::get().getGraphicsDevice());
			if (m_apiSwitch.active)
				onApiSwitched();
		}
	}
private:
	struct ModelEntry {
		const char* name;
		const char* path;
	};
	static constexpr std::array<ModelEntry, 2> AvailableModels = { {
		{ "Lantern (CC0)", "project://assets/models/Lantern/Lantern.glb" },
		{ "DamagedHelmet", "project://assets/models/DamagedHelmet/DamagedHelmet.glb" },
	} };
	static constexpr uint32_t StressGridSize = 100;	// 100 x 100 = 10.000 çizim
	static constexpr uint32_t ApiSwitchIntervalFrames = 20;	// her geçişten sonra bu kadar frame çizilir

	static GraphicsAPI otherAPI(GraphicsAPI api) { return api == GraphicsAPI::OpenGL ? GraphicsAPI::Vulkan : GraphicsAPI::OpenGL; }

	// --- API değiştirme stres testi: belirli aralıklarla OpenGL <-> Vulkan; sonda hata/uyarı sayısı ve süreler ---

	void startApiSwitchTest(uint32_t switches, bool exitWhenDone) {
		if (!RHI::Device::isSupported(GraphicsAPI::Vulkan)) {
			CATALYST_ERROR("API değiştirme testi: Vulkan desteklenmiyor.");
			return;
		}
		m_apiSwitch = {};
		m_apiSwitch.active = true;
		m_apiSwitch.remaining = switches;
		m_apiSwitch.total = switches;
		m_apiSwitch.exitWhenDone = exitWhenDone;
		m_apiSwitch.errorsAtStart = Log::getBuffer().getCount(LogLevel::Error) + Log::getBuffer().getCount(LogLevel::Critical);
		m_apiSwitch.warningsAtStart = Log::getBuffer().getCount(LogLevel::Warn);
		CATALYST_INFO("API değiştirme testi başladı: {0} geçiş, her {1} frame'de bir", switches, ApiSwitchIntervalFrames);
	}

	void updateApiSwitchTest(Application& app) {
		if (!m_apiSwitch.active || m_apiSwitch.waitingForSwitch)
			return;
		if (++m_apiSwitch.frames < ApiSwitchIntervalFrames)
			return;
		m_apiSwitch.frames = 0;
		// Bellek her API'de aynı noktada (geçişten ApiSwitchIntervalFrames frame sonra) ölçülür: sızıntı turdan tura büyür.
		const double privateMB = static_cast<double>(getProcessMemoryUsage().privateBytes) / (1024.0 * 1024.0);
		(app.getGraphicsAPI() == GraphicsAPI::Vulkan ? m_apiSwitch.vulkanMemoryMB : m_apiSwitch.openGLMemoryMB).push_back(privateMB);
		if (m_apiSwitch.remaining == 0) {
			finishApiSwitchTest(app);
			return;
		}
		--m_apiSwitch.remaining;
		m_apiSwitch.waitingForSwitch = true;
		m_apiSwitch.switchStart = std::chrono::steady_clock::now();
		app.requestGraphicsAPI(otherAPI(app.getGraphicsAPI()));
	}

	void onApiSwitched() {
		// Geçiş süresine modelin yeniden yüklenmesi de dahil (kullanıcının gördüğü bekleme).
		const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_apiSwitch.switchStart).count();
		m_apiSwitch.totalMs += milliseconds;
		m_apiSwitch.maxMs = std::max(m_apiSwitch.maxMs, milliseconds);
		++m_apiSwitch.done;
		m_apiSwitch.waitingForSwitch = false;
	}

	void finishApiSwitchTest(Application& app) {
		const uint64_t errors = Log::getBuffer().getCount(LogLevel::Error) + Log::getBuffer().getCount(LogLevel::Critical) - m_apiSwitch.errorsAtStart;
		const uint64_t warnings = Log::getBuffer().getCount(LogLevel::Warn) - m_apiSwitch.warningsAtStart;
		const double average = m_apiSwitch.done > 0 ? m_apiSwitch.totalMs / m_apiSwitch.done : 0.0;
		CATALYST_INFO("API değiştirme testi bitti: {0}/{1} geçiş, ortalama {2:.0f} ms, en uzun {3:.0f} ms, {4} hata, {5} uyarı -> {6}",
			m_apiSwitch.done, m_apiSwitch.total, average, m_apiSwitch.maxMs, errors, warnings,
			errors == 0 && warnings == 0 && m_apiSwitch.done == m_apiSwitch.total ? "GEÇTİ" : "BAŞARISIZ");
		const auto memoryList = [](const std::vector<double>& values) {
			std::string text;
			for (double value : values)
				text += std::format("{}{:.0f}", text.empty() ? "" : " ", value);
			return text;
		};
		CATALYST_INFO("Süreç belleği (private MB) - OpenGL turları: {0} | Vulkan turları: {1}", memoryList(m_apiSwitch.openGLMemoryMB),
			memoryList(m_apiSwitch.vulkanMemoryMB));
		const bool exit = m_apiSwitch.exitWhenDone;
		m_apiSwitch = {};
		if (exit)
			app.close();
	}

	void loadModel(size_t index) {
		RHI::Device& device = Application::get().getGraphicsDevice();
		m_model.destroy(device);
		m_modelIndex = index;
		std::string error;
		if (!m_model.load(device, m_renderer->getMaterialDefaults(), m_models[index].path, &error))
			CATALYST_ERROR("Model yüklenemedi ({0}): {1}", m_models[index].path, error);
	}

	void resetCamera() {
		m_camera.lookAt({ 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f });
		m_camera.moveSpeed = 4.0f;
	}

	// Modeli ~2 birim boyuna ölçekler ve zemine oturtur (Lantern ~25 birim, DamagedHelmet ~2 birim).
	glm::mat4 modelMatrix() const {
		const AABB& bounds = m_model.getBounds();
		if (!bounds.isValid())
			return glm::mat4(1.0f);
		const glm::vec3 size = bounds.max - bounds.min;
		const float scale = m_normalizeModel ? 2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f }) : 1.0f;
		const glm::vec3 center = bounds.getCenter();
		glm::mat4 matrix = glm::rotate(glm::mat4(1.0f), glm::radians(m_modelYaw), { 0.0f, 1.0f, 0.0f });
		matrix = glm::scale(matrix, glm::vec3(scale));
		// Modelin tabanının ortası orijine
		return glm::translate(matrix, { -center.x, -bounds.min.y, -center.z });
	}

	void drawScene() {
		CATALYST_PROFILE_FUNCTION();
		SceneRenderer& renderer = *m_renderer;
		const auto submit = [&](const Mesh& mesh, const Material& material, const glm::mat4& transform) {
			renderer.submit(mesh, mesh.submeshes.front(), material, transform);
		};

		if (m_stressTest) {
			drawStressTest();
			return;
		}

		submit(m_plane, m_groundMaterial, glm::mat4(1.0f));
		if (m_model.isValid())
			m_model.draw(renderer, modelMatrix());

		submit(m_cube, m_redMaterial, glm::translate(glm::mat4(1.0f), { -2.6f, 0.5f, 0.4f }));
		submit(m_sphere, m_blueMaterial, glm::translate(glm::mat4(1.0f), { 2.5f, 0.5f, 0.6f }));
		submit(m_capsule, m_greenMaterial, glm::translate(glm::mat4(1.0f), { -1.4f, 0.7f, -2.2f }));
		// Eşit olmayan ölçek: normaller normal matrisiyle doğru dönüşmeli.
		const glm::mat4 squashed = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), { 1.6f, 0.4f, -2.4f }), glm::radians(30.0f), { 0, 1, 0 }), { 1.6f, 0.8f, 0.8f });
		submit(m_cube, m_missingMaterial, squashed);
	}

	// Draw call başına CPU maliyetini ölçmek için: her biri kendi push constant'larıyla N x N küp.
	void drawStressTest() {
		CATALYST_PROFILE_SCOPE("Sandbox::StressTest");
		const auto start = std::chrono::steady_clock::now();
		const float spacing = 0.3f;
		for (uint32_t y = 0; y < StressGridSize; ++y) {
			for (uint32_t x = 0; x < StressGridSize; ++x) {
				const glm::vec3 position{ (x - StressGridSize * 0.5f) * spacing, 0.1f, (y - StressGridSize * 0.5f) * spacing };
				const Material& material = ((x + y) % 3 == 0) ? m_redMaterial : ((x + y) % 3 == 1) ? m_blueMaterial : m_greenMaterial;
				m_renderer->submit(m_cube, m_cube.submeshes.front(), material, glm::scale(glm::translate(glm::mat4(1.0f), position), glm::vec3(0.2f)));
			}
		}
		m_stressAccumulatedMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (++m_stressFrames == 200) {
			const double perFrameMs = m_stressAccumulatedMs / m_stressFrames;
			CATALYST_INFO("Stres testi: {0} çizim, kayıt süresi ortalama {1:.3f} ms/frame ({2:.3f} µs/çizim)",
				StressGridSize * StressGridSize, perFrameMs, perFrameMs * 1000.0 / (StressGridSize * StressGridSize));
			m_stressAccumulatedMs = 0.0;
			m_stressFrames = 0;
		}
	}

	void addDebugShapes() {
		if (m_showGrid)
			DebugDraw::grid({ 0.0f, 0.002f, 0.0f }, 24.0f, 1.0f, { 0.25f, 0.25f, 0.28f, 0.6f }, 4);
		DebugDraw::axes(Transform{}, 1.0f);

		// Işığın yönü
		const glm::vec3 lightDirection = glm::normalize(m_environment.light.direction);
		const glm::vec3 lightOrigin(0.0f, 4.0f, 0.0f);
		DebugDraw::arrow(lightOrigin - lightDirection * 1.2f, lightOrigin + lightDirection * 1.2f, { 1.0f, 0.85f, 0.2f, 1.0f });
		DebugDraw::sphere(lightOrigin - lightDirection * 1.2f, 0.15f, { 1.0f, 0.85f, 0.2f, 1.0f }, 16);

		if (m_showBounds && m_model.isValid()) {
			const AABB bounds = m_model.getBounds().transformed(modelMatrix());
			DebugDraw::box(bounds.getCenter(), bounds.getExtents(), { 0.2f, 1.0f, 0.6f, 1.0f });
		}
		if (m_frozenFrustum)
			DebugDraw::frustum(*m_frozenFrustum, { 1.0f, 0.4f, 0.9f, 1.0f });
	}

	void handleHotkeys(Application& app, RHI::Device& device) {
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
				startApiSwitchTest(20, false);
			else
				app.requestGraphicsAPI(otherAPI(app.getGraphicsAPI()));
		}
		if (!m_camera.isControlling()) {	// WASD/QE kamerayla çakışmasın
			if (Input::isKeyDown(Key::G))
				m_showGrid = !m_showGrid;
			if (Input::isKeyDown(Key::F))
				toggleFrozenFrustum();
			if (Input::isKeyDown(Key::B)) {
				m_stressTest = !m_stressTest;
				m_stressAccumulatedMs = 0.0;
				m_stressFrames = 0;
				CATALYST_INFO("Stres testi {0} ({1} çizim/frame)", m_stressTest ? "açık" : "kapalı", StressGridSize * StressGridSize);
			}
		}
	}

	void toggleFrozenFrustum() {
		if (m_frozenFrustum) {
			m_frozenFrustum.reset();
			return;
		}
		// Uzak düzlem kısaltılır ki çizim sahnenin içinde kalsın.
		Camera camera = m_cameraData;
		camera.farClip = 8.0f;
		m_frozenFrustum = camera.getProjectionMatrix(m_sceneTarget.getAspectRatio()) * Camera::getViewMatrix(m_camera.transform);
	}

	// --- Arayüz ---

	void drawMenuBar() {
		if (!ImGui::BeginMainMenuBar())
			return;
		if (ImGui::BeginMenu("Görünüm")) {
			ImGui::MenuItem("Sahne penceresi", "F1", &m_showSceneInWindow);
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
				app.requestGraphicsAPI(otherAPI(app.getGraphicsAPI()));
			if (ImGui::MenuItem("API değiştirme testi (20 geçiş)", "Shift+F6", m_apiSwitch.active))
				startApiSwitchTest(20, false);
			ImGui::EndMenu();
		}
		ImGui::TextDisabled("  sağ tık + WASD: kamera  |  F1: sahne penceresi / tam ekran  |  F2: arayüzü gizle");
		ImGui::EndMainMenuBar();
	}

	void drawDockSpace() {
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImGuiID dockspace = ImGui::GetID("SandboxDockSpace");
		// İlk açılışta (imgui.ini yokken) ve istenince varsayılan düzen kurulur.
		const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
		if (m_resetLayout || !node || node->IsEmpty()) {
			m_resetLayout = false;
			ImGui::DockBuilderRemoveNode(dockspace);
			ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
			ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
			ImGuiID center = dockspace;
			ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.27f, nullptr, &center);
			const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.27f, nullptr, &center);
			const ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.55f, nullptr, &right);
			ImGui::DockBuilderDockWindow("Sahne", center);
			ImGui::DockBuilderDockWindow("Log", bottom);
			ImGui::DockBuilderDockWindow("Shader'lar", bottom);
			ImGui::DockBuilderDockWindow("İstatistikler", right);
			ImGui::DockBuilderDockWindow("Sahne Ayarları", rightBottom);
			ImGui::DockBuilderDockWindow("Render Ayarları", rightBottom);
			ImGui::DockBuilderFinish(dockspace);
		}
		// Tam ekran modunda orta bölge saydam: arkadaki sahne görünür.
		const ImGuiDockNodeFlags flags = m_showSceneInWindow ? ImGuiDockNodeFlags_None : ImGuiDockNodeFlags_PassthruCentralNode;
		ImGui::DockSpaceOverViewport(dockspace, viewport, flags);
	}

	void drawViewport() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
		const bool visible = ImGui::Begin("Sahne", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();
		if (visible) {
			// Hedef piksel boyutu: pencerenin içi x framebuffer ölçeği (yüksek DPI). Bir sonraki frame bu boyutta çizilir.
			const ImVec2 available = ImGui::GetContentRegionAvail();
			const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
			m_viewportSize = { std::floor(available.x * scale.x), std::floor(available.y * scale.y) };
			const ImVec2 imageOrigin = ImGui::GetCursorScreenPos();
			if (m_displayTarget.isValid() && available.x > 0.0f && available.y > 0.0f)
				ImGui::Image(UI::textureRef(m_displayTarget.getColor()), available);
			m_viewportHovered = ImGui::IsItemHovered();

			// Sol üstte küçük bir bilgi satırı
			const std::string info = std::format("{}x{}  |  kamera hızı {:.1f}  |  {}", m_sceneTarget.getWidth(), m_sceneTarget.getHeight(),
				m_camera.moveSpeed, m_camera.isControlling() ? "kontrol ediliyor" : "sağ tık: kamera");
			ImGui::GetWindowDrawList()->AddText({ imageOrigin.x + 8.0f, imageOrigin.y + 6.0f }, IM_COL32(255, 255, 255, 200), info.c_str());
		}
		else {
			m_viewportHovered = false;
		}
		ImGui::End();
	}

	void drawSceneSettings() {
		if (!ImGui::Begin("Sahne Ayarları", &m_showSceneSettings)) {
			ImGui::End();
			return;
		}
		ImGui::SeparatorText("Model");
		if (!m_models.empty()) {
			if (ImGui::BeginCombo("glTF", m_models[m_modelIndex].name)) {
				for (size_t i = 0; i < m_models.size(); ++i) {
					if (ImGui::Selectable(m_models[i].name, i == m_modelIndex) && i != m_modelIndex)
						loadModel(i);
				}
				ImGui::EndCombo();
			}
			if (m_model.isValid())
				ImGui::TextDisabled("%zu mesh, %zu örnek, %zu materyal, %zu texture, %u üçgen", m_model.getMeshes().size(), m_model.getInstances().size(),
					m_model.getMaterials().size(), m_model.getTextureCount(), m_model.getTriangleCount());
		}
		ImGui::SliderFloat("Döndür", &m_modelYaw, 0.0f, 360.0f, "%.0f°");
		ImGui::Checkbox("Kendiliğinden dön", &m_autoRotate);
		ImGui::SameLine();
		ImGui::Checkbox("2 birime ölçekle", &m_normalizeModel);

		ImGui::SeparatorText("Kamera");
		ImGui::SliderFloat("FOV", &m_cameraData.fieldOfView, 20.0f, 110.0f, "%.0f°");
		ImGui::DragFloatRange2("Yakın / uzak", &m_cameraData.nearClip, &m_cameraData.farClip, 0.05f, 0.01f, 5000.0f, "%.2f", "%.0f",
			ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Hız", &m_camera.moveSpeed, 0.1f, 50.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
		const glm::vec3& position = m_camera.transform.position;
		ImGui::TextDisabled("konum (%.2f, %.2f, %.2f)  yaw %.0f°  pitch %.0f°", position.x, position.y, position.z, m_camera.getYaw(), m_camera.getPitch());
		if (ImGui::Button("Kamerayı sıfırla"))
			resetCamera();

		ImGui::SeparatorText("Debug çizimi");
		ImGui::Checkbox("Izgara (G)", &m_showGrid);
		ImGui::SameLine();
		ImGui::Checkbox("Model sınırları", &m_showBounds);
		bool frozen = m_frozenFrustum.has_value();
		if (ImGui::Checkbox("Frustum'u dondur (F)", &frozen))
			toggleFrozenFrustum();
		ImGui::Checkbox("Stres testi (B)", &m_stressTest);
		ImGui::End();
	}

	std::unique_ptr<SceneRenderer> m_renderer;
	RenderTarget m_sceneTarget;		// HDR sahne (color + depth)
	RenderTarget m_displayTarget;	// ekrana uygun (sRGB kodlu) kopya: ImGui'de gösterilen
	SceneEnvironment m_environment;
	UI::StatsPanel m_statsPanel;
	UI::LogConsolePanel m_logPanel;

	FlyCamera m_camera;
	Camera m_cameraData;

	Mesh m_plane, m_cube, m_sphere, m_capsule;
	RHI::TextureHandle m_groundTexture;
	Material m_groundMaterial, m_redMaterial, m_blueMaterial, m_greenMaterial, m_missingMaterial;

	std::vector<ModelEntry> m_models;
	size_t m_modelIndex = 0;
	Model m_model;
	float m_modelYaw = 0.0f;
	bool m_autoRotate = false;
	bool m_normalizeModel = true;

	bool m_showUI = true;
	bool m_showSceneInWindow = true;
	bool m_showStats = true, m_showLog = true, m_showShaders = true, m_showRenderSettings = true, m_showSceneSettings = true;
	bool m_showDemo = false;
	bool m_resetLayout = false;
	bool m_viewportHovered = false;
	glm::vec2 m_viewportSize{ 0.0f };

	bool m_showGrid = true;
	bool m_showBounds = false;
	std::optional<glm::mat4> m_frozenFrustum;

	bool m_stressTest = false;
	double m_stressAccumulatedMs = 0.0;
	uint32_t m_stressFrames = 0;

	struct ApiSwitchTest {
		bool active = false;
		bool exitWhenDone = false;
		bool waitingForSwitch = false;
		uint32_t total = 0, remaining = 0, done = 0, frames = 0;
		uint64_t errorsAtStart = 0, warningsAtStart = 0;
		double totalMs = 0.0, maxMs = 0.0;
		std::chrono::steady_clock::time_point switchStart{};
		std::vector<double> openGLMemoryMB, vulkanMemoryMB;
	};
	ApiSwitchTest m_apiSwitch;
};

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
	ApplicationSpecification specification;
	//specification.name = "Catalyst Sandbox";
	//specification.windowWidth = 1280;
	//specification.windowHeight = 720;
	//specification.commandLineArgs = { argc, argv };
	// project:// = sandbox klasörü (assets/, Library/ShaderCache, imgui.ini); exe nereden çalıştırılırsa çalıştırılsın.
	specification.projectDirectory = CATALYST_SANDBOX_PROJECT_DIR;
	// Komut satırı: --rhi=opengl|vulkan (başlangıç grafik API'si), --render-tests [--update-references],
	// --api-switch-test=N.
	specification.commandLineArgs = { argc, argv };
	bool updateReferences = false;
	const bool renderTests = RenderTestLayer::isRequested(specification.commandLineArgs, updateReferences);
	Application app(specification);
	if (renderTests)
		app.emplaceLayer<RenderTestLayer>(updateReferences);
	else
		app.emplaceLayer<SandboxLayer>();
	app.run();
	return renderTests ? RenderTestLayer::getExitCode() : 0;
}
