#include "Scripting/ScriptingSystem.h"
#include "EditorPaths.h"
#include "Core/FileSystem/PathText.h"

#include <Catalyst.h>
#include "Platform/SharedLibrary.h"
#include "Project/Project.h"
#include "Scene/ComponentRegistry.h"
#include "Serialization/SceneSerializer.h"

#include <algorithm>
#include <format>
#include <utility>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(text.begin(), text.end());
	}

	bool isInside(const fs::path& path, const fs::path& directory) {
		const fs::path relative = path.lexically_normal().lexically_relative(directory.lexically_normal());
		return !relative.empty() && *relative.begin() != "..";
	}

	fs::file_time_type writeTime(const fs::path& path) {
		std::error_code ec;
		const fs::file_time_type time = fs::last_write_time(path, ec);
		return ec ? fs::file_time_type::min() : time;
	}

	// Editörün yanındaki motor (Catalyst.dll): motor yeniden derlendiyse eski modül onunla uyumsuz olabilir.
	fs::file_time_type engineWriteTime() {
		const void* engineCode = reinterpret_cast<const void*>(&SceneSerializer::resolveBehaviours);
		return writeTime(Platform::getModulePath(Platform::getModuleOfAddress(engineCode)));
	}
}

ScriptingSystem::ScriptingSystem(const Project& project) {
	m_paths.engineRoot = EditorPaths::getEngineRoot();
	m_paths.projectRoot = project.getRoot();
	m_paths.scriptsDirectory = project.getScriptsDirectory().lexically_normal();
	m_paths.buildDirectory = project.getLibraryDirectory() / "ScriptBuild";
	m_paths.configuration = CATALYST_BUILD_CONFIGURATION;
	m_paths.projectName = project.getSettings().name;
}

ScriptingSystem::~ScriptingSystem() {
	shutdown();
}

void ScriptingSystem::initialize() {
	ScriptModule::cleanShadowDirectory(m_paths.getShadowDirectory());
	std::error_code ec;
	if (fs::is_directory(m_paths.scriptsDirectory, ec))
		m_watcher = std::make_unique<FileWatcher>(m_paths.scriptsDirectory);

	const std::vector<fs::path> scripts = collectScripts();
	if (scripts.empty()) {
		m_status = Status::NoScripts;
		return;
	}
	bool changed = false;
	std::string error;
	if (!ScriptProject::generate(m_paths, scripts, &changed, &error))
		CATALYST_ERROR("Script projesi üretilemedi: {0}", error);
	if (!changed && isModuleFresh(scripts)) {
		if (m_module.load(getNewestLibrary(), m_paths.getShadowDirectory(), &error)) {
			m_status = Status::Ready;
			m_observedWriteTime = m_module.getLoadedWriteTime();
			++m_reloadCount;
			return;
		}
		CATALYST_WARN("Oyun modülü yüklenemedi ({0}); yeniden derleniyor.", error);
	}
	m_compileRequested = true;
	// İlk derleme bitene kadar açılan sahnelerin script'leri bekler (her biri için uyarı yazılmaz); yüklenince bağlanır.
	SceneSerializer::setScriptsPending(true);
}

void ScriptingSystem::update(Scene& editScene, bool canReload) {
	m_canReload = canReload;
	// 1) Script'lerdeki değişiklikler (kaydetme, ekleme, silme, taşıma)
	if (m_watcher) {
		for (const FileChange& change : m_watcher->poll(std::chrono::milliseconds(300))) {
			if (isProjectScript(change.path) || (change.action == FileChange::Action::Renamed && isProjectScript(change.oldPath))) {
				m_compileRequested = true;
				const std::string name = toUtf8(change.path.filename());
				if (std::find(m_changedScripts.begin(), m_changedScripts.end(), name) == m_changedScripts.end())
					m_changedScripts.push_back(name);
			}
		}
	}
	// 2) Biten derleme
	if (std::optional<ScriptBuilder::Result> result = m_builder.poll())
		onBuildFinished(*result);
	// 3) Yeni derleme (sürmekte olan bitince)
	if (m_compileRequested && !m_builder.isRunning())
		startBuild();
	// 4) Visual Studio'dan derlenen modül
	checkExternalBuild();
	// 5) Yeniden yükleme: yalnızca Edit modunda ve derleme sürmüyorken (sürüyorsa daha yeni bir DLL gelecek)
	if ((m_reloadPending || m_unloadPending) && canReload && !m_builder.isRunning() && !m_compileRequested)
		reload(editScene);
}

bool ScriptingSystem::ensureProjectFiles() {
	std::string error;
	if (ScriptProject::generate(m_paths, collectScripts(), nullptr, &error))
		return true;
	CATALYST_ERROR("Script projesi üretilemedi: {0}", error);
	return false;
}

bool ScriptingSystem::prepareForPlay(Scene& editScene) {
	if (m_builder.isRunning() || m_compileRequested)
		return false;
	// Visual Studio derlemeyi bitirmeden hata ayıklayıcıyı başlatmaz: DLL'in yazılması bitti, kararlılık beklenmez.
	if (m_unloadPending || isNewerLibraryAvailable() || m_reloadPending)
		reload(editScene);
	return true;
}

fs::path ScriptingSystem::getNewestLibrary() const {
	const fs::path editor = m_paths.getOutputLibrary(), visualStudio = m_paths.getVisualStudioOutputLibrary();
	const fs::file_time_type editorTime = writeTime(editor), visualStudioTime = writeTime(visualStudio);
	if (editorTime == fs::file_time_type::min() && visualStudioTime == fs::file_time_type::min())
		return {};
	return visualStudioTime > editorTime ? visualStudio : editor;
}

bool ScriptingSystem::isNewerLibraryAvailable() const {
	const fs::path newest = getNewestLibrary();
	if (newest.empty())
		return false;
	const fs::file_time_type time = writeTime(newest);
	return !m_module.isLoaded() ? time != m_failedWriteTime
		: time != m_module.getLoadedWriteTime() || newest != m_module.getPath();
}

void ScriptingSystem::shutdown() {
	m_builder.cancel();
	m_watcher.reset();
	m_module.unload();
}

ScriptingSystem::Status ScriptingSystem::getStatus() const {
	return isCompiling() ? Status::Compiling : m_status;
}

size_t ScriptingSystem::getErrorCount() const {
	return static_cast<size_t>(std::count_if(m_diagnostics.begin(), m_diagnostics.end(),
		[](const ScriptDiagnostic& diagnostic) { return diagnostic.severity == ScriptDiagnostic::Severity::Error; }));
}

size_t ScriptingSystem::getWarningCount() const {
	return m_diagnostics.size() - getErrorCount();
}

std::vector<fs::path> ScriptingSystem::collectScripts() const {
	std::vector<fs::path> scripts = ScriptProject::collectScripts(m_paths.scriptsDirectory);
	std::erase_if(scripts, [&](const fs::path& path) { return !isProjectScript(path); });
	return scripts;
}

bool ScriptingSystem::isProjectScript(const fs::path& path) const {
	// Script klasörü projenin kökü bile olsa Library (derleme çıktısı, üretilen dosyalar) script sayılmaz.
	return ScriptProject::isScriptFile(path) && isInside(path, m_paths.scriptsDirectory)
		&& !isInside(path, m_paths.projectRoot / "Library");
}

bool ScriptingSystem::isModuleFresh(const std::vector<fs::path>& scripts) const {
	const fs::file_time_type module = writeTime(getNewestLibrary());
	if (module == fs::file_time_type::min() || module < engineWriteTime())
		return false;
	return std::all_of(scripts.begin(), scripts.end(), [&](const fs::path& script) { return writeTime(script) <= module; });
}

void ScriptingSystem::startBuild() {
	m_compileRequested = false;
	const std::vector<fs::path> scripts = collectScripts();
	if (scripts.empty()) {
		// Bütün script'ler silindi: modül de kalkar (sahnedeki Behaviour'ların verisi korunur).
		m_diagnostics.clear();
		m_status = Status::NoScripts;
		m_unloadPending = m_module.isLoaded();
		return;
	}
	std::string error;
	if (!ScriptProject::generate(m_paths, scripts, nullptr, &error)) {
		CATALYST_ERROR("Script projesi üretilemedi: {0}", error);
		m_status = Status::Failed;
		return;
	}
	if (!m_builder.start(m_paths, &error)) {
		if (!ScriptBuilder::findMSBuild()) {
			m_status = Status::Unavailable;
			if (!m_unavailableReported)
				CATALYST_ERROR("{0}", error);
			m_unavailableReported = true;
		}
		else {
			m_status = Status::Failed;
			CATALYST_ERROR("Script'ler derlenemedi: {0}", error);
		}
		return;
	}
	CATALYST_INFO("Script'ler derleniyor ({0} dosya)...", scripts.size());
	if (!m_changedScripts.empty()) {
		const std::string files = m_changedScripts.size() == 1 ? m_changedScripts.front()
			: std::format("{} ve {} dosya daha", m_changedScripts.front(), m_changedScripts.size() - 1);
		notify(Notification::Kind::Info, std::format("Kaydedildi: {} - derleniyor...", files));
	}
	else {
		notify(Notification::Kind::Info, "Script'ler derleniyor...");
	}
	m_changedScripts.clear();
}

void ScriptingSystem::onBuildFinished(const ScriptBuilder::Result& result) {
	m_diagnostics = result.diagnostics;
	// Bir script'teki hata (ör. kapanmayan sınıf) editörün ürettiği kayıt dosyasında zincirleme hatalara yol açar;
	// kullanıcı o dosyayı görmez. Script'lerde hata varsa üretilen dosyanınkiler gösterilmez.
	const auto inGenerated = [&](const ScriptDiagnostic& diagnostic) { return isInside(diagnostic.file, m_paths.buildDirectory); };
	const bool scriptErrors = std::any_of(m_diagnostics.begin(), m_diagnostics.end(), [&](const ScriptDiagnostic& diagnostic) {
		return diagnostic.severity == ScriptDiagnostic::Severity::Error && !diagnostic.file.empty() && !inGenerated(diagnostic);
	});
	if (scriptErrors)
		std::erase_if(m_diagnostics, [&](const ScriptDiagnostic& diagnostic) { return !diagnostic.file.empty() && inGenerated(diagnostic); });
	m_lastCompileSeconds = result.seconds;
	for (const ScriptDiagnostic& diagnostic : m_diagnostics) {
		std::string location;
		if (!diagnostic.file.empty())
			location = diagnostic.column > 0 ? std::format("{}({},{}): ", displayPath(diagnostic.file), diagnostic.line, diagnostic.column)
				: std::format("{}({}): ", displayPath(diagnostic.file), diagnostic.line);
		if (diagnostic.severity == ScriptDiagnostic::Severity::Error)
			CATALYST_ERROR("{0}error {1}: {2}", location, diagnostic.code, diagnostic.message);
		else
			CATALYST_WARN("{0}warning {1}: {2}", location, diagnostic.code, diagnostic.message);
	}
	if (result.success) {
		m_status = Status::Ready;
		m_reloadPending = true;
		m_ownBuildFinished = true;
		CATALYST_INFO("Script'ler derlendi ({0:.1f} sn).", result.seconds);
		if (!m_canReload)
			notify(Notification::Kind::Success, std::format("Derlendi ({:.1f} sn); oyun durunca yüklenecek", result.seconds));
		return;
	}
	m_status = Status::Failed;
	SceneSerializer::setScriptsPending(false);	// bundan sonra açılan sahnelerde bulunamayan script'ler uyarılır
	if (getErrorCount() == 0) {
		// Ayrıştırılamayan bir hata (ör. MSBuild'in kendisi): çıktının sonu.
		const std::string& output = result.output;
		const size_t from = output.size() > 1500 ? output.size() - 1500 : 0;
		CATALYST_ERROR("Derleme çıktısı:\n{0}", output.substr(from));
	}
	CATALYST_ERROR("Script'ler derlenemedi: {0} hata.{1}", getErrorCount(),
		m_module.isLoaded() ? " Önceki sürüm yüklü kalıyor." : "");
	notify(Notification::Kind::Error, std::format("Derleme başarısız: {} hata (Konsol)", std::max<size_t>(getErrorCount(), 1)));
}

void ScriptingSystem::checkExternalBuild() {
	const auto now = std::chrono::steady_clock::now();
	if (m_builder.isRunning() || m_compileRequested || now - m_lastExternalCheck < std::chrono::milliseconds(500))
		return;
	m_lastExternalCheck = now;
	const fs::path newest = getNewestLibrary();
	const fs::file_time_type time = writeTime(newest);
	if (time == fs::file_time_type::min() || (time == m_module.getLoadedWriteTime() && newest == m_module.getPath()) || time == m_failedWriteTime) {
		m_stableChecks = 0;
		return;
	}
	// Linker yazmayı bitirsin: iki ölçüm boyunca değişmemiş olmalı.
	if (time != m_observedWriteTime) {
		m_observedWriteTime = time;
		m_stableChecks = 0;
		return;
	}
	if (++m_stableChecks >= 2 && !m_reloadPending) {
		m_reloadPending = true;
		m_stableChecks = 0;
	}
}

void ScriptingSystem::reload(Scene& scene) {
	const bool unloadOnly = m_unloadPending;
	m_reloadPending = false;
	m_unloadPending = false;

	// 1) Modülün tiplerindeki Behaviour'lar veriye (sahnenin içinde, sırası ve alanlarıyla)
	const ScriptModule& module = m_module;
	SceneSerializer::setScriptsPending(false);
	size_t detached = 0;
	if (m_module.isLoaded())
		detached = SceneSerializer::detachBehaviours(scene, [&](const Catalyst::Detail::BehaviourType& type) { return module.owns(type); });
	// 2) Eski modül: kayıtları silinir, DLL boşaltılır
	m_module.unload();
	if (unloadOnly) {
		CATALYST_INFO("Script'ler kaldırıldı ({0} nesnedeki script'lerin verisi korunuyor).", detached);
		return;
	}
	// 3) Yeni modül ve Behaviour'lar (editörün ya da Visual Studio'nun derlediği, hangisi yeniyse)
	const fs::path library = getNewestLibrary();
	const fs::file_time_type time = writeTime(library);
	const bool ownBuild = std::exchange(m_ownBuildFinished, false);
	std::string error;
	if (library.empty() || !m_module.load(library, m_paths.getShadowDirectory(), &error)) {
		m_status = Status::Failed;
		m_failedWriteTime = time;
		CATALYST_ERROR("Oyun modülü yüklenemedi: {0}", library.empty() ? std::string("derlenmiş modül yok") : error);
		notify(Notification::Kind::Error, "Script'ler yüklenemedi (Konsol)");
		return;	// Behaviour'ların verisi sahnede kalır; bir sonraki başarılı yüklemede çözülür
	}
	m_observedWriteTime = m_module.getLoadedWriteTime();
	const size_t resolved = SceneSerializer::resolveBehaviours(scene);
	++m_reloadCount;
	m_status = Status::Ready;
	cleanOldPdbs();
	CATALYST_INFO("Script'ler yüklendi: {0} script tipi, sahnede {1} script.", m_module.getBehaviourTypeCount(), resolved);
	// Modül yüklendiği halde bağlanamayanlar gerçekten yok: bir kez, hepsi birlikte söylenir.
	if (const std::vector<std::string> missing = SceneSerializer::getUnresolvedBehaviourTypes(scene); !missing.empty()) {
		std::string list;
		for (const std::string& name : missing)
			list += (list.empty() ? "" : ", ") + name;
		CATALYST_WARN("Sahnede bulunamayan script'ler: {0} (adı değişmiş ya da silinmiş olabilir); verileri korunuyor.", list);
	}
	const bool fromVisualStudio = library == m_paths.getVisualStudioOutputLibrary();
	notify(Notification::Kind::Success, fromVisualStudio ? std::string("Visual Studio'da derlendi, yüklendi")
		: ownBuild ? std::format("Derlendi ve yüklendi ({:.1f} sn)", m_lastCompileSeconds) : std::string("Script'ler yüklendi"));
}

void ScriptingSystem::cleanOldPdbs() const {
	// Her derleme farklı adlı bir PDB yazar (Catalyst.GameModule.props); en yenisi dışındakiler silinir. Hata ayıklayıcının
	// açık tuttuğu silinemez, bir sonrakinde denenir.
	for (const fs::path& library : { m_paths.getOutputLibrary(), m_paths.getVisualStudioOutputLibrary() }) {
		std::vector<std::pair<fs::file_time_type, fs::path>> pdbs;
		std::error_code ec;
		for (auto it = fs::directory_iterator(library.parent_path(), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
			const std::string name = PathText::toUtf8(it->path().filename());
			if (name.starts_with("GameModule-") && it->path().extension() == ".pdb")
				pdbs.emplace_back(writeTime(it->path()), it->path());
		}
		std::sort(pdbs.begin(), pdbs.end());
		for (size_t i = 0; i + 1 < pdbs.size(); ++i) {
			std::error_code removeError;
			fs::remove(pdbs[i].second, removeError);
		}
	}
}

std::string ScriptingSystem::displayPath(const fs::path& path) const {
	// Console'da kısa: projenin köküne göre.
	const fs::path relative = path.lexically_normal().lexically_relative(m_paths.projectRoot.lexically_normal());
	return toUtf8(relative.empty() || *relative.begin() == ".." ? path : relative);
}
