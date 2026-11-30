#include "Scripting/ScriptRegistry.h"
#include "Platform/SharedLibrary.h"

#include <atomic>
#include <mutex>
#include <unordered_map>

using namespace Catalyst;
using namespace Catalyst::Scripting;

namespace {
	thread_local ModuleId t_registering = 0;
	std::atomic<ModuleId> s_nextModuleId{ 1 };

	struct Libraries {
		std::mutex mutex;
		std::unordered_map<void*, ModuleId> byLibrary;
	};

	Libraries& libraries() {
		static Libraries instance;
		return instance;
	}
}

ModuleRegistrationScope::ModuleRegistrationScope(ModuleId id) : m_previous(t_registering) {
	t_registering = id;
}

ModuleRegistrationScope::~ModuleRegistrationScope() {
	t_registering = m_previous;
}

ModuleId Scripting::getRegisteringModule() {
	return t_registering;
}

ModuleId Scripting::allocateModuleId() {
	return s_nextModuleId.fetch_add(1);
}

void Scripting::setModuleLibrary(ModuleId id, void* library) {
	Libraries& state = libraries();
	std::lock_guard lock(state.mutex);
	for (auto it = state.byLibrary.begin(); it != state.byLibrary.end();) {
		if (it->second == id)
			it = state.byLibrary.erase(it);
		else
			++it;
	}
	if (library)
		state.byLibrary[library] = id;
}

ModuleId Scripting::findModuleOfAddress(const void* address) {
	void* library = Platform::getModuleOfAddress(address);
	if (!library)
		return 0;
	Libraries& state = libraries();
	std::lock_guard lock(state.mutex);
	const auto it = state.byLibrary.find(library);
	return it != state.byLibrary.end() ? it->second : 0;
}

size_t Scripting::unregisterModule(ModuleId id) {
	if (id == 0)
		return 0;
	return Internal::unregisterBehaviourTypes(id) + Internal::unregisterReflection(id);
}
