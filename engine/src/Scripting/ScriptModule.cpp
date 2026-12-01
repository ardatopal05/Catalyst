#include "Scripting/ScriptModule.h"
#include "Core/FileSystem/PathText.h"
#include "Catalyst/Scene/Behaviour.h"
#include "Core/Log/EngineLog.h"
#include "Platform/SharedLibrary.h"
#include "Scene/ComponentRegistry.h"

#include <atomic>
#include <format>

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
#endif

using namespace Catalyst;
namespace fs = std::filesystem;

namespace {
	constexpr const char* ShadowPrefix = "GameModule-";

	uint32_t processId() {
#ifdef _WIN32
		return static_cast<uint32_t>(GetCurrentProcessId());
#else
		return 0;
#endif
	}

	std::atomic<uint32_t> s_loadCounter{ 0 };
}

ScriptModule::~ScriptModule() {
	unload();
}

bool ScriptModule::load(const fs::path& library, const fs::path& shadowDirectory, std::string* error) {
	unload();
	const auto fail = [&](std::string message) {
		if (error)
			*error = std::move(message);
		return false;
	};

	std::error_code ec;
	const fs::file_time_type writeTime = fs::last_write_time(library, ec);
	if (ec)
		return fail(std::format("'{}' bulunamadı", library.string()));

	// Kopya: <shadow>/GameModule-<süreç>-<sayaç>.dll. Aynı klasörü paylaşan başka bir editörle çakışmasın diye süreç kimliği.
	fs::create_directories(shadowDirectory, ec);
	const fs::path copy = shadowDirectory / std::format("{}{}-{}.dll", ShadowPrefix, processId(), s_loadCounter.fetch_add(1));
	fs::copy_file(library, copy, fs::copy_options::overwrite_existing, ec);
	if (ec)
		return fail(std::format("'{}' kopyalanamadı: {}", library.string(), ec.message()));

	const Scripting::ModuleId id = Scripting::allocateModuleId();
	void* handle = nullptr;
	std::string loadError;
	{
		// DLL'in statik kurulumunda yapılan kayıtlar da bu modülün.
		Scripting::ModuleRegistrationScope scope(id);
		handle = Platform::loadLibrary(copy, &loadError);
	}
	if (!handle) {
		Scripting::unregisterModule(id);
		fs::remove(copy, ec);
		return fail(std::format("'{}' yüklenemedi: {}", PathText::toUtf8(library.filename()), loadError));
	}
	using RegisterFunction = void (*)();
	const auto registerModule = reinterpret_cast<RegisterFunction>(Platform::getLibrarySymbol(handle, RegisterFunctionName));
	if (!registerModule) {
		Scripting::unregisterModule(id);
		Platform::freeLibrary(handle);
		fs::remove(copy, ec);
		return fail(std::format("'{}' bir oyun modülü değil ({} yok)", PathText::toUtf8(library.filename()), RegisterFunctionName));
	}
	Scripting::setModuleLibrary(id, handle);
	{
		Scripting::ModuleRegistrationScope scope(id);
		registerModule();
	}

	m_library = handle;
	m_id = id;
	m_path = library;
	m_shadowCopy = copy;
	m_writeTime = writeTime;
	CATALYST_CORE_INFO("Oyun modülü yüklendi: {0} ({1} script)", PathText::toUtf8(library.filename()), getBehaviourTypeCount());
	return true;
}

void ScriptModule::unload() {
	if (!m_library)
		return;
	Scripting::unregisterModule(m_id);
	Scripting::setModuleLibrary(m_id, nullptr);
	Platform::freeLibrary(m_library);
	std::error_code ec;
	fs::remove(m_shadowCopy, ec);
	m_library = nullptr;
	m_id = 0;
	m_path.clear();
	m_shadowCopy.clear();
	m_writeTime = {};
}

bool ScriptModule::owns(const Detail::BehaviourType& type) const {
	return m_id != 0 && ComponentRegistry::getBehaviourTypeOwner(type) == m_id;
}

size_t ScriptModule::getBehaviourTypeCount() const {
	size_t count = 0;
	for (const Detail::BehaviourType* type : ComponentRegistry::getBehaviourTypes())
		count += owns(*type) ? 1 : 0;
	return count;
}

void ScriptModule::cleanShadowDirectory(const fs::path& shadowDirectory) {
	std::error_code ec;
	for (auto it = fs::directory_iterator(shadowDirectory, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
		const std::string name = PathText::toUtf8(it->path().filename());
		if (name.starts_with(ShadowPrefix) && it->path().extension() == ".dll") {
			std::error_code removeError;
			fs::remove(it->path(), removeError);	// yüklü olan kopya kilitli: silinmez, sorun değil
		}
	}
}
