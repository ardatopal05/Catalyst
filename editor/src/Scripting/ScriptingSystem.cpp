#include "Scripting/ScriptingSystem.h"

#include <Catalyst.h>
#include "Platform/SharedLibrary.h"
#include "Project/Project.h"
#include "Scene/ComponentRegistry.h"
#include "Serialization/SceneSerializer.h"

#include <algorithm>
#include <format>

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
	m_paths.engineRoot = fs::path(CATALYST_ENGINE_ROOT_DIR).lexically_normal();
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
		if (m_module.load(m_paths.getOutputLibrary(), m_paths.getShadowDirectory(), &error)) {
			m_status = Status::Ready;
			m_observedWriteTime = m_module.getLoadedWriteTime();
			++m_reloadCount;
			return;
		}
		CATALYST_WARN("Oyun modülü yüklenemedi ({0}); yeniden derleniyor.", error);
	}
	m_compileRequested = true;
}

void ScriptingSystem::update(Scene& editScene, bool canReload) {
	// 1) Script'lerdeki değişiklikler (kaydetme, ekleme, silme, taşıma)
	if (m_watcher) {
		for (const FileChange& change : m_watcher->poll(std::chrono::milliseconds(300))) {
			if (isProjectScript(change.path) || (change.action == FileChange::Action::Renamed && isProjectScript(change.oldPath)))
				m_compileRequested = true;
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
	const fs::file_time_type module = writeTime(m_paths.getOutputLibrary());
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
}

void ScriptingSystem::onBuildFinished(const ScriptBuilder::Result& result) {
	m_diagnostics = result.diagnostics;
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
		CATALYST_INFO("Script'ler derlendi ({0:.1f} sn).", result.seconds);
		return;
	}
	m_status = Status::Failed;
	if (getErrorCount() == 0) {
		// Ayrıştırılamayan bir hata (ör. MSBuild'in kendisi): çıktının sonu.
		const std::string& output = result.output;
		const size_t from = output.size() > 1500 ? output.size() - 1500 : 0;
		CATALYST_ERROR("Derleme çıktısı:\n{0}", output.substr(from));
	}
	CATALYST_ERROR("Script'ler derlenemedi: {0} hata.{1}", getErrorCount(),
		m_module.isLoaded() ? " Önceki sürüm yüklü kalıyor." : "");
}

void ScriptingSystem::checkExternalBuild() {
	const auto now = std::chrono::steady_clock::now();
	if (m_builder.isRunning() || m_compileRequested || now - m_lastExternalCheck < std::chrono::milliseconds(500))
		return;
	m_lastExternalCheck = now;
	const fs::file_time_type time = writeTime(m_paths.getOutputLibrary());
	if (time == fs::file_time_type::min() || time == m_module.getLoadedWriteTime() || time == m_failedWriteTime) {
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
	size_t detached = 0;
	if (m_module.isLoaded())
		detached = SceneSerializer::detachBehaviours(scene, [&](const Catalyst::Detail::BehaviourType& type) { return module.owns(type); });
	// 2) Eski modül: kayıtları silinir, DLL boşaltılır
	m_module.unload();
	if (unloadOnly) {
		CATALYST_INFO("Script'ler kaldırıldı ({0} nesnedeki script'lerin verisi korunuyor).", detached);
		return;
	}
	// 3) Yeni modül ve Behaviour'lar
	const fs::file_time_type time = writeTime(m_paths.getOutputLibrary());
	std::string error;
	if (!m_module.load(m_paths.getOutputLibrary(), m_paths.getShadowDirectory(), &error)) {
		m_status = Status::Failed;
		m_failedWriteTime = time;
		CATALYST_ERROR("Oyun modülü yüklenemedi: {0}", error);
		return;	// Behaviour'ların verisi sahnede kalır; bir sonraki başarılı yüklemede çözülür
	}
	m_observedWriteTime = m_module.getLoadedWriteTime();
	const size_t resolved = SceneSerializer::resolveBehaviours(scene);
	++m_reloadCount;
	m_status = Status::Ready;
	cleanOldPdbs();
	CATALYST_INFO("Script'ler yüklendi: {0} script tipi, sahnede {1} script.", m_module.getBehaviourTypeCount(), resolved);
}

void ScriptingSystem::cleanOldPdbs() const {
	// Her derleme farklı adlı bir PDB yazar (Catalyst.GameModule.props); en yenisi dışındakiler silinir. Hata ayıklayıcının
	// açık tuttuğu silinemez, bir sonrakinde denenir.
	const fs::path directory = m_paths.getOutputLibrary().parent_path();
	std::vector<std::pair<fs::file_time_type, fs::path>> pdbs;
	std::error_code ec;
	for (auto it = fs::directory_iterator(directory, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
		const std::string name = it->path().filename().string();
		if (name.starts_with("GameModule-") && it->path().extension() == ".pdb")
			pdbs.emplace_back(writeTime(it->path()), it->path());
	}
	std::sort(pdbs.begin(), pdbs.end());
	for (size_t i = 0; i + 1 < pdbs.size(); ++i) {
		std::error_code removeError;
		fs::remove(pdbs[i].second, removeError);
	}
}

std::string ScriptingSystem::displayPath(const fs::path& path) const {
	// Console'da kısa: projenin köküne göre.
	const fs::path relative = path.lexically_normal().lexically_relative(m_paths.projectRoot.lexically_normal());
	return toUtf8(relative.empty() || *relative.begin() == ".." ? path : relative);
}
