#pragma once
#include "Core/Base.h"

#include <cstdint>

namespace Catalyst::Scripting {
	// Kayıtların sahibi (roadmap 8.3). Oyun modülü (GameModule.dll) yüklenirken yapılan bütün kayıtlar (reflection
	// tipleri, enum'lar, Behaviour tipleri) onun adına tutulur ve modül boşaltılmadan önce silinir: kayıt defterlerinde
	// boşaltılmış bir DLL'in koduna ya da verisine işaret eden hiçbir şey kalmaz. 0: motor ya da uygulamanın kendisi
	// (sandbox, testler); bunların kayıtları hiç silinmez.
	using ModuleId = uint64_t;

	// Kapsam süresince (tek thread'den, modül yüklenirken) yapılan kayıtlar id'ye aittir.
	class CATALYST_API ModuleRegistrationScope {
	public:
		explicit ModuleRegistrationScope(ModuleId id);
		~ModuleRegistrationScope();
		ModuleRegistrationScope(const ModuleRegistrationScope&) = delete;
		ModuleRegistrationScope& operator=(const ModuleRegistrationScope&) = delete;
	private:
		ModuleId m_previous;
	};

	CATALYST_API ModuleId getRegisteringModule();
	CATALYST_API ModuleId allocateModuleId();

	// Yüklü bir modülün DLL handle'ı: kapsam dışında yapılan Behaviour kayıtları (oyun kodu bir Behaviour'u ilk kez
	// addComponent ile eklediğinde) kodunun bulunduğu DLL'den sahibine bağlanır.
	CATALYST_API void setModuleLibrary(ModuleId id, void* library);
	CATALYST_API ModuleId findModuleOfAddress(const void* address);

	// Modülün bütün kayıtlarını siler. Kaç kayıt silindiği döner.
	CATALYST_API size_t unregisterModule(ModuleId id);

	namespace Internal {
		// Kayıt defterlerinin kendi parçaları (TypeRegistry.cpp, ComponentRegistry.cpp).
		size_t unregisterReflection(ModuleId id);
		size_t unregisterBehaviourTypes(ModuleId id);
	}
}
