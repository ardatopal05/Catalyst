#include "EditorLayer.h"
#include "Audio/AudioEngine.h"
#include "Audio/AudioSettings.h"
#include "Core/FileSystem/PathText.h"
#include "EditorActions.h"
#include "Scene/Prefab.h"
#include "UI/EditorUI.h"
#include "Serialization/Yaml.h"

#include <yaml-cpp/yaml.h>

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>	// DockBuilder (varsayılan düzen)
#include <imguizmo/ImGuizmo.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	// Dosya adında kullanılamayan karakterler atılır.
	std::string sanitizeFileName(const std::string& name) {
		std::string result;
		for (const char c : name) {
			if (std::string_view("\\/:*?\"<>|").find(c) == std::string_view::npos)
				result += c;
		}
		while (!result.empty() && (result.back() == ' ' || result.back() == '.'))
			result.pop_back();
		return result;
	}
}

EditorLayer::EditorLayer(Project project, std::filesystem::path resources) : Layer("EditorLayer"), m_resources(std::move(resources)) {
	m_context.project = std::move(project);
}

void EditorLayer::onAttach() {
	Application& app = Application::get();
	// Kullanıcının tercihleri (arayüz ölçeği vb.); proje Hub'ın son projeler listesine girer.
	m_preferences = EditorPreferences::load();
#ifndef CATALYST_DIST
	// Self-test'ler kullanıcının son projeler listesini ve tercihlerini değiştirmez (geçici projeler listeye girmesin).
	const ApplicationCommandLineArgs& startArgs = app.getSpecification().commandLineArgs;
	for (int i = 1; i < startArgs.count; ++i) {
		if (std::string_view(startArgs[i]).starts_with("--self-test"))
			m_preferences.persistent = false;
	}
#endif
	m_preferences.addRecent(m_context.project);
	m_preferences.save();
	m_console.clearOnPlay = m_preferences.clearConsoleOnPlay;
	AudioEngine::setMuted(m_preferences.muteGameAudio);
	Gui::loadFonts(m_resources, m_preferences.uiScale);
	Gui::applyTheme(m_preferences.uiScale);
	ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;
	// ImGui ilk kez oluşturulan pencereye odaklanır ve odaklanan pencere dock'unda öne geçer (en son oluşturulan
	// Işıklandırma). Açılışta asıl paneller öne alınır.
	m_focusQueue = { m_inspector.getTitle(), m_contentBrowser.getTitle(), m_sceneView.getTitle() };

	m_renderer = std::make_unique<SceneRenderer>(app.getGraphicsDevice(), app.getAssetManager());
	m_context.assets = &app.getAssetManager();
	m_context.renderer = m_renderer.get();
	m_context.thumbnails = &m_contentBrowser.getThumbnails();

	// Oyun kodu sahneden önce: modül güncelse yüklenir ve sahnedeki script'ler bulunur; değilse arka planda derlenir ve
	// bitince sahnedeki script'ler çözülür.
	m_scripting = std::make_unique<ScriptingSystem>(m_context.project);
	m_scripting->initialize();
	m_externalEditor = std::make_unique<ExternalEditor>(m_scripting->getPaths());
	m_instance = std::make_unique<EditorInstance>(m_context.project.getRoot());
	m_context.openScript = [this](const std::filesystem::path& file, int line, int column) {
		const ExternalEditorKind kind = getExternalEditor();
		if (kind == ExternalEditorKind::VisualStudio)
			m_scripting->ensureProjectFiles();
		m_externalEditor->openFile(kind, file, line, column);
	};

	// Proje en son açık olan sahneyle (yoksa başlangıç sahnesiyle) açılır.
	const ProjectSettings& settings = m_context.project.getSettings();
	const UUID last = loadLastScene();
	const UUID scene = last.isValid() && m_context.assets->getMetadata(last) ? last : settings.startScene;
	if (!(scene.isValid() && openScene(scene)))
		newScene();
	const ApplicationCommandLineArgs& args = app.getSpecification().commandLineArgs;
	for (int i = 1; i < args.count; ++i) {
		// Visual Studio'da F5 açık editör yokken editörü bununla açar: script'ler yüklenince Play.
		if (std::string_view(args[i]) == "--play")
			requestPlayFromDebugger();
	}
#ifndef CATALYST_DIST
	for (int i = 1; i < args.count; ++i) {
		const std::string_view argument = args[i];
		if (argument.starts_with("--external-editor="))
			m_externalEditorOverride = ExternalEditor::fromString(argument.substr(std::string_view("--external-editor=").size()));
		if (!argument.starts_with("--self-test"))
			continue;
		const EditorSelfTest::Mode mode = argument == "--self-test=workflow" ? EditorSelfTest::Mode::Workflow
			: argument == "--self-test=reopen" ? EditorSelfTest::Mode::Reopen
			: argument == "--self-test=scripting" ? EditorSelfTest::Mode::Scripting
			: argument == "--self-test=ide" ? EditorSelfTest::Mode::Ide
			: argument == "--self-test=criteria" ? EditorSelfTest::Mode::Criteria
			: argument == "--self-test=input" ? EditorSelfTest::Mode::Input
			: argument == "--self-test=physics" ? EditorSelfTest::Mode::Physics
			: argument == "--self-test=prefab" ? EditorSelfTest::Mode::Prefab
			: argument == "--self-test=audio" ? EditorSelfTest::Mode::Audio
			: argument == "--self-test=animation" ? EditorSelfTest::Mode::Animation
			: argument == "--self-test=tour" ? EditorSelfTest::Mode::Tour
			: argument == "--self-test=ui" ? EditorSelfTest::Mode::UI
			: argument == "--self-test=sample-build" ? EditorSelfTest::Mode::SampleBuild
			: argument == "--self-test=sample" ? EditorSelfTest::Mode::Sample
			: argument == "--self-test=sample-tour" ? EditorSelfTest::Mode::SampleTour
			: argument == "--self-test=sample-bench" ? EditorSelfTest::Mode::SampleBench : EditorSelfTest::Mode::Basic;
		EditorSelfTest::Hooks hooks;
		hooks.save = [this] { return saveScene(); };
		hooks.play = [this] { play(); };
		hooks.stop = [this] { stop(); };
		hooks.simulate = [this] { simulate(); };
		hooks.openPrefab = [this](UUID prefab) { runAction(PendingAction::OpenPrefab, prefab); };
		hooks.closePrefab = [this] { closePrefab(); };
		hooks.scripting = m_scripting.get();
		hooks.externalEditor = m_externalEditor.get();
		m_selfTest = std::make_unique<EditorSelfTest>(m_context, m_sceneView, m_contentBrowser, mode, std::move(hooks));
	}
#endif
	CATALYST_INFO("Proje açıldı: {0} ({1})", settings.name, m_context.project.getRoot().string());
}

void EditorLayer::onDetach() {
	stop();
	RHI::Device& device = Application::get().getGraphicsDevice();
	m_sceneView.destroy(device);
	m_gameView.destroy(device);
	m_contentBrowser.getThumbnails().destroy(device);
	m_context.editScene.reset();
	// Behaviour'lar sahneyle birlikte yok edildi; modül ancak şimdi boşaltılabilir.
	m_scripting->shutdown();
	m_context.openScript = nullptr;
	m_externalEditor.reset();
	m_instance.reset();
	m_renderer.reset();
	m_context.renderer = nullptr;
	m_context.thumbnails = nullptr;
	saveLastScene();
}

// --- Sahne dosyaları ---

UUID EditorLayer::loadLastScene() const {
	UUID scene = UUID::invalid();
	if (const std::optional<YAML::Node> state = Yaml::loadFile(m_context.project.getLibraryDirectory() / "EditorState.yaml"))
		Yaml::readKey(*state, "lastScene", scene);
	return scene;
}

void EditorLayer::saveLastScene() const {
	YAML::Emitter out;
	out << YAML::BeginMap << YAML::Key << "lastScene" << YAML::Value;
	Yaml::write(out, m_context.sceneAsset);
	out << YAML::EndMap;
	Yaml::writeFile(m_context.project.getLibraryDirectory() / "EditorState.yaml", out.c_str());
}

std::filesystem::path EditorLayer::getScenePath(UUID asset) const {
	const auto* assets = dynamic_cast<const EditorAssetManager*>(m_context.assets);
	const AssetMetadata* metadata = assets ? assets->getMetadata(asset) : nullptr;
	if (!metadata || metadata->type != AssetType::Scene || !metadata->hasFile())
		return {};
	return assets->getRegistry().getAbsolutePath(*metadata);
}

void EditorLayer::newScene() {
	stop();
	m_context.editScene = std::make_unique<Scene>("Yeni Sahne");
	Actions::populateDefaultScene(*m_context.editScene);
	m_context.sceneAsset = UUID::invalid();
	m_context.history.clear();
	m_context.selection.clear();
}

bool EditorLayer::openScene(UUID asset) {
	const std::filesystem::path path = getScenePath(asset);
	if (path.empty()) {
		CATALYST_ERROR("Sahne açılamadı: asset bulunamadı ({0:016X}).", asset.getValue());
		return false;
	}
	std::string error;
	std::unique_ptr<Scene> scene = SceneSerializer::load(path, &error);
	if (!scene) {
		CATALYST_ERROR("Sahne açılamadı ({0}): {1}", path.string(), error);
		return false;
	}
	stop();
	m_context.editScene = std::move(scene);
	m_context.sceneAsset = asset;
	m_context.history.clear();
	m_context.selection.clear();
	saveLastScene();
	CATALYST_INFO("Sahne açıldı: {0}", PathText::toUtf8(path.filename()));
	return true;
}

bool EditorLayer::saveScene() {
	if (m_context.isPlaying()) {
		CATALYST_WARN("Oyun çalışırken sahne kaydedilmez: önce durdurun (Play'deki değişiklikler Stop'ta atılır).");
		return false;
	}
	if (m_prefabStage)
		return savePrefab();
	const std::filesystem::path path = getScenePath(m_context.sceneAsset);
	if (path.empty()) {
		m_saveAsName = m_context.editScene->getName();
		m_openSaveAsModal = true;
		return false;
	}
	std::string error;
	if (!SceneSerializer::save(*m_context.editScene, path, &error)) {
		CATALYST_ERROR("Sahne kaydedilemedi ({0}): {1}", path.string(), error);
		return false;
	}
	m_context.history.markSaved();
	CATALYST_INFO("Sahne kaydedildi: {0}", PathText::toUtf8(path.filename()));
	return true;
}

bool EditorLayer::saveSceneAs(const std::string& requestedName) {
	const std::string name = sanitizeFileName(requestedName);
	auto* assets = dynamic_cast<EditorAssetManager*>(m_context.assets);
	if (name.empty() || !assets)
		return false;
	const std::filesystem::path path = m_context.project.getAssetsDirectory() / "Scenes" / (name + ".cscene");
	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);
	m_context.editScene->setName(name);
	std::string error;
	if (!SceneSerializer::save(*m_context.editScene, path, &error)) {
		CATALYST_ERROR("Sahne kaydedilemedi ({0}): {1}", path.string(), error);
		return false;
	}
	// Dosya izleyicisini beklemeden kaydedilir: kimliği hemen lazım.
	const AssetMetadata* metadata = assets->getRegistry().onFileAdded(path);
	if (!metadata)
		return false;
	m_context.sceneAsset = metadata->id;
	m_context.history.markSaved();
	saveLastScene();
	// Projenin ilk kaydedilen sahnesi başlangıç sahnesi olur.
	ProjectSettings& settings = m_context.project.getSettings();
	if (!settings.startScene.isValid()) {
		settings.startScene = metadata->id;
		m_context.project.save();
	}
	CATALYST_INFO("Sahne kaydedildi: {0}", metadata->path);
	return true;
}

void EditorLayer::requestAction(PendingAction action, UUID scene) {
	if (m_context.history.isDirty()) {
		m_pendingAction = action;
		m_pendingScene = scene;
		m_openUnsavedModal = true;
		return;
	}
	runAction(action, scene);
}

void EditorLayer::runAction(PendingAction action, UUID scene) {
	// Prefab düzenlenirken sahne işlemleri: önce sahneye dönülür, sonra sahnenin kendi kaydedilmemiş değişiklikleri sorulur.
	if (m_prefabStage && (action == PendingAction::NewScene || action == PendingAction::OpenScene || action == PendingAction::Quit)) {
		closePrefab();
		requestAction(action, scene);
		return;
	}
	switch (action) {
	case PendingAction::NewScene: newScene(); break;
	case PendingAction::OpenScene: openScene(scene); break;
	case PendingAction::Quit: Application::get().close(); break;
	case PendingAction::OpenPrefab:
		closePrefab();
		openPrefab(scene);
		break;
	case PendingAction::ClosePrefab: closePrefab(); break;
	case PendingAction::None: break;
	}
}

// --- Prefab düzenleme modu ---

std::filesystem::path EditorLayer::getPrefabPath(UUID asset) const {
	const auto* assets = dynamic_cast<const EditorAssetManager*>(m_context.assets);
	const AssetMetadata* metadata = assets ? assets->getMetadata(asset) : nullptr;
	if (!metadata || metadata->type != AssetType::Prefab || !metadata->hasFile())
		return {};
	return assets->getRegistry().getAbsolutePath(*metadata);
}

void EditorLayer::openPrefab(UUID prefab) {
	const std::filesystem::path path = getPrefabPath(prefab);
	if (path.empty()) {
		CATALYST_ERROR("Prefab açılamadı: asset bulunamadı ({0:016X}).", prefab.getValue());
		return;
	}
	std::ifstream file(path, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	auto scene = std::make_unique<Scene>(PathText::toUtf8(path.stem()));
	std::string error;
	if (!file || !SceneSerializer::deserialize(*scene, text, &error) || scene->getRootEntities().empty()) {
		CATALYST_ERROR("Prefab açılamadı ({0}): {1}", PathText::toUtf8(path.filename()), error.empty() ? std::string("içerik okunamadı") : error);
		return;
	}
	stop();
	if (!m_prefabStage) {
		PrefabStage stage;
		stage.scene = std::move(m_context.editScene);
		stage.sceneAsset = m_context.sceneAsset;
		stage.history = std::move(m_context.history);
		stage.selection = m_context.selection.getEntities();
		stage.camera = m_sceneView.getCamera();
		m_prefabStage = std::move(stage);
	}
	m_context.editScene = std::move(scene);
	m_context.sceneAsset = UUID::invalid();
	m_context.editingPrefab = prefab;
	m_context.history = CommandHistory();
	m_context.selection.select(m_context.editScene->getRootEntities().front().getID());
	m_context.focusRequested = true;
	m_prefabGeneration = 0;
	CATALYST_INFO("Prefab düzenleniyor: {0}", PathText::toUtf8(path.filename()));
}

void EditorLayer::closePrefab() {
	if (!m_prefabStage)
		return;
	stop();
	m_context.editScene = std::move(m_prefabStage->scene);
	m_context.sceneAsset = m_prefabStage->sceneAsset;
	m_context.history = std::move(m_prefabStage->history);
	m_context.selection.setEntities(m_prefabStage->selection);
	m_sceneView.getCamera() = m_prefabStage->camera;
	m_context.editingPrefab = UUID::invalid();
	m_prefabStage.reset();
	m_prefabGeneration = 0;	// sahnedeki örnekler prefab'ın yeni haliyle eşitlensin
}

bool EditorLayer::savePrefab() {
	const std::vector<Entity> roots = m_context.editScene->getRootEntities();
	if (roots.size() != 1) {
		CATALYST_ERROR("Prefab kaydedilemedi: prefab'ın tek bir kök nesnesi olmalı ({0} var). Diğerlerini kökün altına taşıyın.", roots.size());
		return false;
	}
	if (!Actions::writePrefabFile(m_context, m_context.editingPrefab, SceneSerializer::serializeEntities(*m_context.editScene, roots)))
		return false;
	m_context.history.markSaved();
	CATALYST_INFO("Prefab kaydedildi: {0}", roots.front().getName());
	return true;
}

// --- Play modu ---

void EditorLayer::play() {
	if (m_context.isPlaying())
		return;
	if (m_prefabStage) {
		CATALYST_WARN("Prefab düzenlenirken oyun başlatılamaz: önce sahneye dönün.");
		return;
	}
	if (m_console.clearOnPlay)
		m_console.clear();
	// Ses: önizleme susar, gruplar projenin ayarlarıyla başlar (oyun Audio::setVolume ile değiştirir).
	AudioEngine::stopPreview();
	AudioEngine::applySettings(AudioSettings::getProject());
	AudioEngine::setGamePaused(false);
	// Play: düzenlenen sahnenin kopyası çalışır; Stop'ta kopya atılır (Unity'deki gibi).
	m_context.runtimeScene = SceneHost::copy(*m_context.editScene);
	m_context.playState = PlayState::Play;
	// Unity'deki gibi: Play'de Oyun görünümü odağa gelir (oyunun girdisi onun odağına bağlı).
	m_gameView.open = true;
	m_focusQueue.push_back(m_gameView.getTitle());
}

void EditorLayer::simulate() {
	if (m_context.isPlaying() || m_prefabStage)
		return;
	// Yalnızca fizik: düzenlenen sahnenin kopyasında, script'ler çalışmadan (yerleşimi denemek için).
	m_context.runtimeScene = SceneHost::copy(*m_context.editScene);
	m_context.playState = PlayState::Simulate;
}

void EditorLayer::stop() {
	if (!m_context.runtimeScene)
		return;
	SceneHost::stopRuntime(*m_context.runtimeScene);
	m_context.runtimeScene.reset();
	m_context.playState = PlayState::Edit;
	m_context.stepRequested = false;
	AudioEngine::setGamePaused(false);
}

void EditorLayer::togglePause() {
	if (m_context.playState == PlayState::Play)
		m_context.playState = PlayState::Paused;
	else if (m_context.playState == PlayState::Paused)
		m_context.playState = PlayState::Play;
}

// --- Frame ---

void EditorLayer::onUpdate(Timestep ts) {
	RHI::Device& device = Application::get().getGraphicsDevice();
	// Visual Studio'da F5 (açık editöre Play isteği)
	if (m_instance && m_instance->takePlayRequest())
		requestPlayFromDebugger();
	// Script'ler: değişince derlenir; derleme bitince (yalnızca Edit modunda) yeniden yüklenir.
	// Prefab düzenlenirken yeniden yükleme sahneye dönülene kadar bekler (kenardaki sahnenin script'leri de modülün).
	m_scripting->update(*m_context.editScene, m_context.isEditing() && !m_prefabStage);
	// Prefab'lar değişince (kaydedildi, dosyası değişti) açık sahnedeki örnekler güncellenir; override'lar korunur.
	if (m_context.isEditing() && m_context.assets && m_context.assets->getGeneration() != m_prefabGeneration) {
		m_prefabGeneration = m_context.assets->getGeneration();
		PrefabUtility::propagate(*m_context.editScene, *m_context.assets);
	}
	for (ScriptingSystem::Notification& notification : m_scripting->takeNotifications())
		notify(notification.kind, std::move(notification.text));
	updatePlayRequest();
	// Duraklatılınca oyunun sesleri olduğu yerde bekler; "sesi kapat" tercihi kalıcı.
	AudioEngine::setGamePaused(m_context.playState == PlayState::Paused);
	if (AudioEngine::isMuted() != m_preferences.muteGameAudio) {
		m_preferences.muteGameAudio = AudioEngine::isMuted();
		m_preferences.save();
	}
	if (m_selfTest)
		m_selfTest->beforeRuntimeUpdate();
	if (m_context.runtimeScene) {
		if (m_context.playState == PlayState::Play) {
			SceneHost::updateRuntime(*m_context.runtimeScene, ts);
		}
		else if (m_context.playState == PlayState::Simulate) {
			SceneHost::updateSimulation(*m_context.runtimeScene, ts);
		}
		else if (m_context.stepRequested) {
			SceneHost::updateRuntime(*m_context.runtimeScene, Timestep(1.0f / 60.0f));
			m_context.stepRequested = false;
		}
	}
	else {
		SceneHost::updateEditor(*m_context.editScene, ts);
	}
	m_sceneView.update(m_context, ts.getSeconds());
	if (m_selfTest) {
		m_selfTest->update();
		if (m_selfTest->isFinished()) {
			s_exitCode = m_selfTest->getFailures();
			m_selfTest.reset();
			Application::get().close();
		}
	}
	RHI::CommandList& commandList = device.getCommandList();
	m_sceneView.render(m_context, device, commandList);
	m_gameView.render(m_context, device, commandList);
	m_contentBrowser.getThumbnails().render(m_context, device, commandList);
}

void EditorLayer::onEvent(Event& event) {
	EventDispatcher dispatcher(event);
	dispatcher.dispatch<WindowCloseEvent>([this](WindowCloseEvent&) {
		// Kaydedilmemiş değişiklik varsa kapanma durdurulur ve sorulur.
		if (!m_context.history.isDirty())
			return false;
		requestAction(PendingAction::Quit);
		return true;
	});
}

void EditorLayer::handleShortcuts() {
	const ImGuiIO& io = ImGui::GetIO();
	if (io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
	const bool ctrl = io.KeyCtrl, shift = io.KeyShift;
	if (ctrl) {
		if (pressed(ImGuiKey_S)) {
			if (shift) {
				if (!m_prefabStage) {
					m_saveAsName = m_context.editScene->getName();
					m_openSaveAsModal = true;
				}
			}
			else {
				saveScene();
			}
		}
		if (pressed(ImGuiKey_N))
			requestAction(PendingAction::NewScene);
		if (pressed(ImGuiKey_O))
			m_openSceneModal = true;
		if (pressed(ImGuiKey_Z) && m_context.isEditing())
			shift ? m_context.history.redo(m_context) : m_context.history.undo(m_context);
		if (pressed(ImGuiKey_Y) && m_context.isEditing())
			m_context.history.redo(m_context);
		if (pressed(ImGuiKey_P)) {
			if (shift)
				togglePause();
			else
				m_context.isPlaying() ? stop() : play();
		}
		if (pressed(ImGuiKey_D))
			Actions::duplicateSelection(m_context);
		if (pressed(ImGuiKey_C))
			Actions::copySelection(m_context);
		if (pressed(ImGuiKey_V))
			Actions::paste(m_context);
		return;
	}
	// Oyun girdi alırken (Play, Oyun görünümü odakta) tek tuşluk kısayollar oyunundur (W gizmo değiştirmez, Delete silmez).
	if (m_gameView.isReceivingInput(m_context))
		return;
	if (pressed(ImGuiKey_Delete))
		Actions::deleteSelection(m_context);
	if (pressed(ImGuiKey_F2))
		m_hierarchy.beginRename(m_context);
	// Tek harfli kısayollar kamera uçarken (sağ tık + WASD) çalışmaz.
	if (!m_sceneView.getCamera().isControlling() && !io.KeyAlt) {
		if (pressed(ImGuiKey_F))
			m_context.focusRequested = true;
		if (pressed(ImGuiKey_W))
			m_context.gizmoMode = GizmoMode::Translate;
		if (pressed(ImGuiKey_E))
			m_context.gizmoMode = GizmoMode::Rotate;
		if (pressed(ImGuiKey_R))
			m_context.gizmoMode = GizmoMode::Scale;
		if (pressed(ImGuiKey_Q))
			m_context.gizmoMode = GizmoMode::None;
	}
}

void EditorLayer::onImGuiRender() {
	ImGuizmo::BeginFrame();
	handleShortcuts();
	if (m_context.requestedScene.isValid()) {
		requestAction(PendingAction::OpenScene, m_context.requestedScene);
		m_context.requestedScene = UUID::invalid();
	}
	if (m_context.requestedPrefab.isValid()) {
		// Sahnedeyken sahne kenara konur (kaydetmeye gerek yok); başka bir prefab düzenleniyorsa önce o sorulur.
		if (m_context.isEditing()) {
			if (m_prefabStage)
				requestAction(PendingAction::OpenPrefab, m_context.requestedPrefab);
			else
				runAction(PendingAction::OpenPrefab, m_context.requestedPrefab);
		}
		m_context.requestedPrefab = UUID::invalid();
	}

	// Oyun çalışırken arayüz renk tonuyla belli olur (Play'deki değişiklikler Stop'ta atılır).
	const bool playing = m_context.isPlaying();
	if (playing) {
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.22f, 0.20f, 0.17f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_MenuBarBg, ImVec4(0.30f, 0.24f, 0.14f, 1.0f));
	}
	drawDockSpace();
	m_hierarchy.onImGuiRender(m_context);
	m_inspector.onImGuiRender(m_context);
	m_sceneView.onImGuiRender(m_context);
	m_gameView.onImGuiRender(m_context);
	m_console.onImGuiRender(m_context);
	m_contentBrowser.onImGuiRender(m_context);
	m_lighting.onImGuiRender(m_context);
	m_renderGraph.onImGuiRender(m_context);
	m_projectSettings.onImGuiRender(m_context);
	m_preferencesWindow.onImGuiRender(m_context);
	if (m_showStats)
		m_stats.draw(Application::get().getGraphicsDevice(), &m_showStats);
	if (m_showImGuiDemo)
		ImGui::ShowDemoWindow(&m_showImGuiDemo);
	if (playing)
		ImGui::PopStyleColor(2);
	drawNotifications();
	// Varsayılan düzende her dock'un ilk sekmesi önde (pencereler bir frame önce oluşmuş olmalı).
	if (!m_focusQueue.empty() && ImGui::GetFrameCount() > 2) {
		ImGui::SetWindowFocus(m_focusQueue.front());
		m_focusQueue.erase(m_focusQueue.begin());
	}
	drawModals();
	updateTitle();
}

void EditorLayer::drawDockSpace() {
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(viewport->WorkPos);
	ImGui::SetNextWindowSize(viewport->WorkSize);
	ImGui::SetNextWindowViewport(viewport->ID);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse
		| ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus
		| ImGuiWindowFlags_MenuBar;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	ImGui::Begin("##EditorDockSpace", nullptr, flags);
	ImGui::PopStyleVar(3);
	drawMenuBar();
	drawToolbar();
	const ImGuiID dockspace = ImGui::GetID("EditorDockSpace");
	if (m_resetLayout || !ImGui::DockBuilderGetNode(dockspace)) {
		buildDefaultLayout(dockspace);
		m_resetLayout = false;
	}
	ImGui::DockSpace(dockspace, ImVec2(0.0f, 0.0f));
	ImGui::End();
}

void EditorLayer::buildDefaultLayout(unsigned int dockspace) {
	// Unity'ye benzer: solda Hiyerarşi, ortada Sahne/Oyun, sağda Inspector, altta Konsol (ve Proje).
	ImGui::DockBuilderRemoveNode(dockspace);
	ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetMainViewport()->WorkSize);
	ImGuiID center = dockspace;
	const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
	const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.27f, nullptr, &center);
	const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
	ImGui::DockBuilderDockWindow(m_hierarchy.getTitle(), left);
	ImGui::DockBuilderDockWindow(m_inspector.getTitle(), right);
	ImGui::DockBuilderDockWindow(m_lighting.getTitle(), right);
	ImGui::DockBuilderDockWindow(m_renderGraph.getTitle(), right);
	ImGui::DockBuilderDockWindow("İstatistikler", right);
	ImGui::DockBuilderDockWindow(m_contentBrowser.getTitle(), bottom);
	ImGui::DockBuilderDockWindow(m_console.getTitle(), bottom);
	ImGui::DockBuilderDockWindow(m_sceneView.getTitle(), center);
	ImGui::DockBuilderDockWindow(m_gameView.getTitle(), center);
	ImGui::DockBuilderFinish(dockspace);
	m_focusQueue = { m_inspector.getTitle(), m_contentBrowser.getTitle(), m_sceneView.getTitle() };
}

void EditorLayer::drawMenuBar() {
	if (!ImGui::BeginMenuBar())
		return;
	const bool editing = m_context.isEditing();
	if (ImGui::BeginMenu("Dosya")) {
		if (ImGui::MenuItem(ICON_FA_FILE "  Yeni sahne", "Ctrl+N", false, editing))
			requestAction(PendingAction::NewScene);
		if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Sahne aç...", "Ctrl+O", false, editing))
			m_openSceneModal = true;
		if (ImGui::MenuItem(ICON_FA_FLOPPY_DISK "  Kaydet", "Ctrl+S", false, editing))
			saveScene();
		if (ImGui::MenuItem("Farklı kaydet...", "Ctrl+Shift+S", false, editing && !m_prefabStage)) {
			m_saveAsName = m_context.editScene->getName();
			m_openSaveAsModal = true;
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Bu sahneyi başlangıç sahnesi yap", nullptr, false, m_context.sceneAsset.isValid())) {
			m_context.project.getSettings().startScene = m_context.sceneAsset;
			m_context.project.save();
		}
		ImGui::Separator();
		if (ImGui::MenuItem(ICON_FA_XMARK "  Çıkış"))
			requestAction(PendingAction::Quit);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Düzen")) {
		const std::string undo = m_context.history.canUndo() ? "Geri al: " + m_context.history.getUndoName() : std::string("Geri al");
		const std::string redo = m_context.history.canRedo() ? "Yinele: " + m_context.history.getRedoName() : std::string("Yinele");
		if (ImGui::MenuItem((ICON_FA_ROTATE_LEFT "  " + undo).c_str(), "Ctrl+Z", false, editing && m_context.history.canUndo()))
			m_context.history.undo(m_context);
		if (ImGui::MenuItem((ICON_FA_ROTATE_RIGHT "  " + redo).c_str(), "Ctrl+Y", false, editing && m_context.history.canRedo()))
			m_context.history.redo(m_context);
		ImGui::Separator();
		const bool hasSelection = m_context.selection.hasEntities();
		if (ImGui::MenuItem(ICON_FA_COPY "  Kopyala", "Ctrl+C", false, hasSelection))
			Actions::copySelection(m_context);
		if (ImGui::MenuItem(ICON_FA_PASTE "  Yapıştır", "Ctrl+V", false, Actions::canPaste(m_context)))
			Actions::paste(m_context);
		if (ImGui::MenuItem(ICON_FA_CLONE "  Çoğalt", "Ctrl+D", false, editing && hasSelection))
			Actions::duplicateSelection(m_context);
		if (ImGui::MenuItem(ICON_FA_TRASH "  Sil", "Delete", false, editing && hasSelection))
			Actions::deleteSelection(m_context);
		ImGui::Separator();
		if (ImGui::MenuItem(ICON_FA_LOCATION_CROSSHAIRS "  Seçime odaklan", "F", false, hasSelection))
			m_context.focusRequested = true;
		ImGui::Separator();
		ImGui::MenuItem(m_projectSettings.getTitle(), nullptr, &m_projectSettings.open);
		ImGui::MenuItem(m_preferencesWindow.getTitle(), nullptr, &m_preferencesWindow.open);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Nesne")) {
		Actions::drawCreateMenuItems(m_context);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Script")) {
		const ExternalEditorKind editor = getExternalEditor();
		const std::string open = editor == ExternalEditorKind::System ? std::string(ICON_FA_FOLDER_OPEN "  Script klasörünü aç")
			: std::format(ICON_FA_CODE "  Projeyi {} ile aç", ExternalEditor::getName(editor));
		if (ImGui::MenuItem(open.c_str())) {
			m_scripting->ensureProjectFiles();
			m_externalEditor->openProject(editor);
		}
		if (ImGui::MenuItem(ICON_FA_HAMMER "  Script'leri derle", nullptr, false, !m_scripting->isCompiling()))
			m_scripting->requestCompile();
		ImGui::Separator();
		ImGui::MenuItem(m_preferencesWindow.getTitle(), nullptr, &m_preferencesWindow.open);
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Pencere")) {
		ImGui::MenuItem(m_hierarchy.getTitle(), nullptr, &m_hierarchy.open);
		ImGui::MenuItem(m_inspector.getTitle(), nullptr, &m_inspector.open);
		ImGui::MenuItem(m_sceneView.getTitle(), nullptr, &m_sceneView.open);
		ImGui::MenuItem(m_gameView.getTitle(), nullptr, &m_gameView.open);
		ImGui::MenuItem(m_contentBrowser.getTitle(), nullptr, &m_contentBrowser.open);
		ImGui::MenuItem(m_console.getTitle(), nullptr, &m_console.open);
		ImGui::MenuItem(m_lighting.getTitle(), nullptr, &m_lighting.open);
		ImGui::MenuItem(m_renderGraph.getTitle(), nullptr, &m_renderGraph.open);
		ImGui::MenuItem(ICON_FA_CHART_LINE "  İstatistikler", nullptr, &m_showStats);
		ImGui::Separator();
		if (ImGui::MenuItem("Düzeni sıfırla")) {
			for (Panel* panel : std::initializer_list<Panel*>{ &m_hierarchy, &m_inspector, &m_sceneView, &m_gameView, &m_contentBrowser, &m_console, &m_lighting })
				panel->open = true;
			m_resetLayout = true;
		}
#ifndef CATALYST_DIST
		ImGui::Separator();
		ImGui::MenuItem("ImGui demo penceresi", nullptr, &m_showImGuiDemo);
#endif
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Grafik")) {
		Application& app = Application::get();
		RHI::Device& device = app.getGraphicsDevice();
		const GraphicsAPI api = device.getAPI();
		if (ImGui::MenuItem("OpenGL", nullptr, api == GraphicsAPI::OpenGL, api != GraphicsAPI::OpenGL))
			app.requestGraphicsAPI(GraphicsAPI::OpenGL);
		if (ImGui::MenuItem("Vulkan", nullptr, api == GraphicsAPI::Vulkan, api != GraphicsAPI::Vulkan))
			app.requestGraphicsAPI(GraphicsAPI::Vulkan);
		ImGui::Separator();
		bool vsync = device.isVSync();
		if (ImGui::MenuItem("VSync", nullptr, &vsync))
			device.setVSync(vsync);
		ImGui::EndMenu();
	}
	ImGui::EndMenuBar();
}

void EditorLayer::drawToolbar() {
	// Ortada Play / Pause / Step; solda geri al / yinele.
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 5.0f));
	ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 6.0f, ImGui::GetCursorPosY() + 4.0f));
	const bool editing = m_context.isEditing();
	ImGui::BeginDisabled(!editing || !m_context.history.canUndo());
	if (ImGui::Button(ICON_FA_ROTATE_LEFT))
		m_context.history.undo(m_context);
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("Geri al (Ctrl+Z)%s", m_context.history.canUndo() ? (": " + m_context.history.getUndoName()).c_str() : "");
	ImGui::SameLine();
	ImGui::BeginDisabled(!editing || !m_context.history.canRedo());
	if (ImGui::Button(ICON_FA_ROTATE_RIGHT))
		m_context.history.redo(m_context);
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("Yinele (Ctrl+Y)");
	if (m_prefabStage) {
		// Prefab düzenleme modu: sahneye dönüş ve düzenlenen prefab
		ImGui::SameLine();
		const bool backToScene = ImGui::Button(ICON_FA_ARROW_LEFT "  Sahne");
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("Sahneye dön ('%s')", m_prefabStage->scene ? m_prefabStage->scene->getName().c_str() : "");
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(Gui::PrefabColor, ICON_FA_CUBE "  Prefab: %s%s", m_context.editScene->getName().c_str(),
			m_context.history.isDirty() ? " *" : "");
		// En sonda: dönüş prefab modunu (ve yukarıda kullanılan verisini) kapatır.
		if (backToScene)
			requestAction(PendingAction::ClosePrefab);
	}

	const float buttonWidth = ImGui::GetFrameHeight() * 1.6f;
	const float groupWidth = buttonWidth * 4.0f + ImGui::GetStyle().ItemSpacing.x * 3.0f;
	ImGui::SameLine((ImGui::GetWindowWidth() - groupWidth) * 0.5f);
	const bool playing = m_context.isPlaying();
	ImGui::BeginDisabled(m_prefabStage.has_value());	// prefab düzenlenirken oyun yok
	if (Gui::toggleButton(playing ? ICON_FA_STOP "##play" : ICON_FA_PLAY "##play", playing, playing ? "Durdur (Ctrl+P)" : "Oynat (Ctrl+P)"))
		playing ? stop() : play();
	ImGui::SameLine();
	const bool simulating = m_context.playState == PlayState::Simulate;
	ImGui::BeginDisabled(simulating);	// Simulate'te duraklatma yok (Stop ile biter)
	if (Gui::toggleButton(ICON_FA_PAUSE "##pause", m_context.playState == PlayState::Paused, "Duraklat (Ctrl+Shift+P)")) {
		if (playing)
			togglePause();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(m_context.playState != PlayState::Paused);
	if (ImGui::Button(ICON_FA_FORWARD_STEP "##step"))
		m_context.stepRequested = true;
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
		ImGui::SetTooltip("Tek frame ilerlet (duraklatılmışken)");
	ImGui::SameLine();
	ImGui::BeginDisabled(m_context.isPlaying() && !simulating);
	if (Gui::toggleButton(ICON_FA_FLASK "##simulate", simulating, "Simulate: yalnızca fizik, script'ler çalışmaz (Stop ile geri döner)"))
		simulating ? stop() : simulate();
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	drawScriptStatus();
	ImGui::PopStyleVar();
	ImGui::Dummy(ImVec2(0.0f, 2.0f));
}

void EditorLayer::requestPlayFromDebugger() {
	// Oynuyorsa önce durur: yeni derlenen kod Stop'tan sonra yüklenir, oyun onunla yeniden başlar.
	stop();
	Application::get().getWindow().focus();
	m_gameView.open = true;
	m_focusQueue.push_back(m_gameView.getTitle());
	m_playRequested = true;
	m_playRequestTime = std::chrono::steady_clock::now();
	CATALYST_INFO("Visual Studio: oyun başlatılıyor (script'ler hazır olunca).");
	notify(ScriptingSystem::Notification::Kind::Info, "Visual Studio: oyun başlatılıyor...");
}

void EditorLayer::updatePlayRequest() {
	if (!m_playRequested || !m_context.isEditing())
		return;
	// Kaydetmenin dosya izleyicisine ulaşması için kısa bir bekleme; sonra süren derleme bitene kadar ve en yeni modül
	// yüklenene kadar (Visual Studio'nun az önce derlediği). Bir şey takılırsa en geç 90 sn sonra yine de başlar.
	const auto waited = std::chrono::steady_clock::now() - m_playRequestTime;
	if (waited < std::chrono::milliseconds(600))
		return;
	if (!m_scripting->prepareForPlay(*m_context.editScene) && waited < std::chrono::seconds(90))
		return;
	m_playRequested = false;
	play();
	m_focusQueue.push_back(m_gameView.getTitle());
	CATALYST_INFO("Visual Studio: Play ({0} ms sonra; script'ler: {1}).",
		std::chrono::duration_cast<std::chrono::milliseconds>(waited).count(), m_scripting->getModule().isLoaded() ? "yüklü" : "yok");
}

void EditorLayer::notify(ScriptingSystem::Notification::Kind kind, std::string text) {
	m_toasts.push_back({ kind, std::move(text), ImGui::GetTime() });
	if (m_toasts.size() > 4)
		m_toasts.erase(m_toasts.begin());
}

void EditorLayer::drawNotifications() {
	// Sağ altta, en yenisi altta; birkaç saniye sonra solarak kaybolur. Her şeyin üstünde (ön plan çizimi), tıklamayı engellemez.
	const double now = ImGui::GetTime();
	std::erase_if(m_toasts, [&](const Toast& toast) {
		return now - toast.time > (toast.kind == ScriptingSystem::Notification::Kind::Error ? 7.0 : 4.0);
	});
	if (m_toasts.empty())
		return;
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
	const ImGuiStyle& style = ImGui::GetStyle();
	const ImVec2 padding(style.WindowPadding.x, style.FramePadding.y + 4.0f);
	float bottom = viewport->WorkPos.y + viewport->WorkSize.y - 14.0f;
	for (size_t i = m_toasts.size(); i-- > 0;) {
		const Toast& toast = m_toasts[i];
		const double duration = toast.kind == ScriptingSystem::Notification::Kind::Error ? 7.0 : 4.0;
		const float alpha = static_cast<float>(std::clamp((duration - (now - toast.time)) / 0.5, 0.0, 1.0));
		const char* icon = toast.kind == ScriptingSystem::Notification::Kind::Success ? ICON_FA_CIRCLE_CHECK
			: toast.kind == ScriptingSystem::Notification::Kind::Error ? ICON_FA_CIRCLE_XMARK : ICON_FA_CIRCLE_INFO;
		const ImVec4 accent = toast.kind == ScriptingSystem::Notification::Kind::Success ? ImVec4(0.55f, 0.80f, 0.55f, alpha)
			: toast.kind == ScriptingSystem::Notification::Kind::Error ? ImVec4(0.95f, 0.45f, 0.40f, alpha) : ImVec4(0.55f, 0.72f, 0.95f, alpha);
		const ImVec2 iconSize = ImGui::CalcTextSize(icon), textSize = ImGui::CalcTextSize(toast.text.c_str());
		const float gap = style.ItemSpacing.x + 2.0f;
		const ImVec2 size(padding.x * 2.0f + iconSize.x + gap + textSize.x, padding.y * 2.0f + std::max(iconSize.y, textSize.y));
		const ImVec2 max(viewport->WorkPos.x + viewport->WorkSize.x - 14.0f, bottom), min(max.x - size.x, max.y - size.y);
		ImVec4 background = style.Colors[ImGuiCol_PopupBg];
		background.w = 0.96f * alpha;
		draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(background), 6.0f);
		draw->AddRect(min, max, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.6f * alpha)), 6.0f);
		draw->AddText(ImVec2(min.x + padding.x, min.y + padding.y), ImGui::ColorConvertFloat4ToU32(accent), icon);
		ImVec4 text = style.Colors[ImGuiCol_Text];
		text.w *= alpha;
		draw->AddText(ImVec2(min.x + padding.x + iconSize.x + gap, min.y + padding.y), ImGui::ColorConvertFloat4ToU32(text), toast.text.c_str());
		bottom = min.y - 6.0f;
	}
}

ExternalEditorKind EditorLayer::getExternalEditor() const {
	if (m_externalEditorOverride)
		return *m_externalEditorOverride;
	return ExternalEditor::fromString(m_preferences.externalEditor).value_or(ExternalEditor::getDefault());
}

void EditorLayer::drawScriptStatus() {
	// Sağda: script'lerin derleme durumu (Unity'nin sağ alttaki derleme göstergesi gibi).
	const ScriptingSystem& scripting = *m_scripting;
	const ScriptingSystem::Status status = scripting.getStatus();
	if (status == ScriptingSystem::Status::NoScripts)
		return;
	std::string label, tooltip;
	ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
	switch (status) {
	case ScriptingSystem::Status::Compiling: {
		static constexpr const char* Frames[] = { ICON_FA_HOURGLASS_START, ICON_FA_HOURGLASS_HALF, ICON_FA_HOURGLASS_END };
		label = std::string(Frames[static_cast<int>(ImGui::GetTime() * 3.0) % 3]) + "  Derleniyor";
		tooltip = "Script'ler derleniyor.";
		break;
	}
	case ScriptingSystem::Status::Ready:
		label = scripting.isReloadPending() ? ICON_FA_CIRCLE_PAUSE "  Script'ler" : ICON_FA_CIRCLE_CHECK "  Script'ler";
		tooltip = scripting.isReloadPending() ? "Yeni derlenen script'ler oyun durunca yüklenecek."
			: std::format("Script'ler güncel ({} script tipi). Son derleme {:.1f} sn.", scripting.getModule().getBehaviourTypeCount(), scripting.getLastCompileSeconds());
		color = ImVec4(0.55f, 0.80f, 0.55f, 1.0f);
		break;
	case ScriptingSystem::Status::Failed:
		label = std::format(ICON_FA_CIRCLE_XMARK "  {} hata", scripting.getErrorCount());
		tooltip = scripting.getModule().isLoaded() ? "Derleme başarısız; önceki sürüm yüklü. Hatalar Konsol'da." : "Derleme başarısız. Hatalar Konsol'da.";
		color = ImVec4(0.95f, 0.45f, 0.40f, 1.0f);
		break;
	case ScriptingSystem::Status::Unavailable:
		label = ICON_FA_TRIANGLE_EXCLAMATION "  Derleyici yok";
		tooltip = "Visual Studio 2022 (C++ ile masaüstü geliştirme) ya da Build Tools for Visual Studio bulunamadı.";
		color = ImVec4(0.95f, 0.75f, 0.35f, 1.0f);
		break;
	default:
		break;
	}
	if (status != ScriptingSystem::Status::Failed && scripting.getWarningCount() > 0)
		label += std::format("  " ICON_FA_TRIANGLE_EXCLAMATION " {}", scripting.getWarningCount());
	const float width = ImGui::CalcTextSize(label.c_str()).x;
	ImGui::SameLine(ImGui::GetWindowWidth() - width - ImGui::GetStyle().WindowPadding.x - 10.0f);
	ImGui::AlignTextToFramePadding();
	ImGui::TextColored(color, "%s", label.c_str());
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("%s", tooltip.c_str());
}

void EditorLayer::drawModals() {
	if (m_openUnsavedModal) {
		ImGui::OpenPopup("Kaydedilmemiş değişiklikler");
		m_openUnsavedModal = false;
	}
	if (m_openSaveAsModal) {
		ImGui::OpenPopup("Sahneyi kaydet");
		m_openSaveAsModal = false;
	}
	if (m_openSceneModal) {
		ImGui::OpenPopup("Sahne aç");
		m_openSceneModal = false;
	}
	const ImVec2 center = ImGui::GetMainViewport()->GetCenter();

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal("Kaydedilmemiş değişiklikler", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::Text(m_prefabStage ? ICON_FA_TRIANGLE_EXCLAMATION "  '%s' prefab'ında kaydedilmemiş değişiklikler var."
			: ICON_FA_TRIANGLE_EXCLAMATION "  '%s' sahnesinde kaydedilmemiş değişiklikler var.", m_context.editScene->getName().c_str());
		ImGui::Spacing();
		if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Kaydet", ImVec2(120.0f, 0.0f))) {
			ImGui::CloseCurrentPopup();
			if (m_context.sceneAsset.isValid() || m_prefabStage) {
				if (saveScene())
					runAction(m_pendingAction, m_pendingScene);
			}
			else {
				// Dosyası yok: önce "Farklı kaydet", sonra işlem.
				m_afterSaveAs = m_pendingAction;
				m_saveAsName = m_context.editScene->getName();
				m_openSaveAsModal = true;
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Kaydetme", ImVec2(120.0f, 0.0f))) {
			ImGui::CloseCurrentPopup();
			m_context.history.markSaved();
			runAction(m_pendingAction, m_pendingScene);
		}
		ImGui::SameLine();
		if (ImGui::Button("İptal", ImVec2(120.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
			ImGui::CloseCurrentPopup();
			m_pendingAction = PendingAction::None;
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (ImGui::BeginPopupModal("Sahneyi kaydet", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();
		ImGui::SetNextItemWidth(320.0f);
		const bool enter = Gui::inputText("##name", m_saveAsName, ImGuiInputTextFlags_EnterReturnsTrue);
		const std::string name = sanitizeFileName(m_saveAsName);
		const std::filesystem::path path = m_context.project.getSettings().assetsDirectory / "Scenes" / (name + ".cscene");
		ImGui::TextDisabled("%s", PathText::toGenericUtf8(path).c_str());
		std::error_code ec;
		if (!name.empty() && std::filesystem::exists(m_context.project.getRoot() / path, ec))
			ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.3f, 1.0f), ICON_FA_TRIANGLE_EXCLAMATION "  Bu adda bir sahne var: üzerine yazılacak.");
		ImGui::BeginDisabled(name.empty());
		if (ImGui::Button(ICON_FA_FLOPPY_DISK "  Kaydet", ImVec2(120.0f, 0.0f)) || (enter && !name.empty())) {
			ImGui::CloseCurrentPopup();
			if (saveSceneAs(name) && m_afterSaveAs != PendingAction::None)
				runAction(m_afterSaveAs, m_pendingScene);
			m_afterSaveAs = PendingAction::None;
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("İptal", ImVec2(120.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
			ImGui::CloseCurrentPopup();
			m_afterSaveAs = PendingAction::None;
		}
		ImGui::EndPopup();
	}

	ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(420.0f, 360.0f), ImGuiCond_Appearing);
	if (ImGui::BeginPopupModal("Sahne aç", nullptr)) {
		std::vector<const AssetMetadata*> scenes;
		for (const AssetMetadata* metadata : m_context.assets->getAssets()) {
			if (metadata->type == AssetType::Scene && metadata->hasFile() && !metadata->missing)
				scenes.push_back(metadata);
		}
		std::sort(scenes.begin(), scenes.end(), [](const AssetMetadata* a, const AssetMetadata* b) { return a->path < b->path; });
		ImGui::BeginChild("##scenes", ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
		if (scenes.empty())
			ImGui::TextDisabled("Projede sahne yok.");
		for (const AssetMetadata* metadata : scenes) {
			ImGui::PushID(metadata->path.c_str());
			const std::string label = std::string(ICON_FA_MOUNTAIN_SUN "  ") + metadata->path;
			if (ImGui::Selectable(label.c_str(), metadata->id == m_context.sceneAsset, ImGuiSelectableFlags_AllowDoubleClick)
				&& ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				ImGui::CloseCurrentPopup();
				requestAction(PendingAction::OpenScene, metadata->id);
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		ImGui::TextDisabled("Açmak için çift tıklayın.");
		ImGui::SameLine(ImGui::GetWindowWidth() - 100.0f);
		if (ImGui::Button("Kapat", ImVec2(90.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
}

void EditorLayer::updateTitle() {
	std::string title = std::format("Catalyst Editor - {} - {}{}{}", m_context.project.getSettings().name, m_prefabStage ? "Prefab: " : "",
		m_context.editScene->getName(), m_context.history.isDirty() ? "*" : "");
	if (m_context.playState == PlayState::Play)
		title += " [oynatılıyor]";
	else if (m_context.playState == PlayState::Paused)
		title += " [duraklatıldı]";
	else if (m_context.playState == PlayState::Simulate)
		title += " [simulate]";
	if (title != m_lastTitle) {
		Application::get().getWindow().setTitle(title);
		m_lastTitle = title;
	}
}
