#include "Catalyst/Reflection.h"
#include "Core/Log/EngineLog.h"
#include "Reflection/BuiltinTypes.h"
#include "Scripting/ScriptRegistry.h"

#include <algorithm>
#include <map>
#include <mutex>

using namespace Catalyst;
using namespace Catalyst::Reflection;

namespace {
	template<typename T>
	struct Entry {
		std::unique_ptr<T> info;
		Scripting::ModuleId owner = 0;	// kaydı yapan oyun modülü (0: motor ya da uygulama)
	};

	struct Registry {
		std::recursive_mutex mutex;
		// İsimle sıralı (editörde listeler kararlı olsun). unique_ptr: dönen pointer'lar yeniden kayıtta bile geçerli
		// kalmasın diye değil, map yeniden düzenlenince adres değişmesin diye; yeniden kayıt yeni nesne oluşturur.
		std::map<std::string, Entry<TypeInfo>, std::less<>> types;
		std::map<std::string, Entry<EnumInfo>, std::less<>> enums;
		bool builtinsRegistered = false;
	};

	Registry& registry() {
		static Registry instance;
		return instance;
	}

	// Motorun bileşenleri ilk sorguda bir kez kaydedilir (statik kurulum sırasına bağlı kalmamak için).
	void ensureBuiltins(Registry& r) {
		if (r.builtinsRegistered)
			return;
		r.builtinsRegistered = true;
		// İlk sorgu bir oyun modülü yüklenirken gelebilir: motorun tipleri yine de motorundur (modülle silinmez).
		Scripting::ModuleRegistrationScope engineScope(0);
		registerBuiltinTypes();
	}

	// Oyun modülü motorun (ya da başka bir sahibin) tipini ezemez: ör. "Light" adlı bir script motorun Light bileşeninin
	// yerini alırsa sahne dosyaları bozulur. Aynı sahibin yeniden kaydı (hot reload) öncekinin yerini alır.
	template<typename T>
	bool claim(Registry& r, std::map<std::string, Entry<T>, std::less<>>& table, T&& info, const char* what) {
		const Scripting::ModuleId owner = Scripting::getRegisteringModule();
		if (owner != 0)
			ensureBuiltins(r);
		const std::string name = info.name;
		if (const auto it = table.find(name); it != table.end() && it->second.owner != owner) {
			CATALYST_CORE_ERROR("Script {0} '{1}' kaydedilemedi: bu ad motorda ya da başka bir modülde kullanılıyor; yeniden adlandırın.", what, name);
			return false;
		}
		table[name] = Entry<T>{ std::make_unique<T>(std::move(info)), owner };
		return true;
	}

	template<typename T>
	size_t removeOwned(std::map<std::string, Entry<T>, std::less<>>& table, Scripting::ModuleId owner) {
		return std::erase_if(table, [owner](const auto& item) { return item.second.owner == owner; });
	}
}

const EnumValue* EnumInfo::find(int64_t value) const {
	const auto it = std::find_if(values.begin(), values.end(), [&](const EnumValue& entry) { return entry.value == value; });
	return it != values.end() ? &*it : nullptr;
}

const EnumValue* EnumInfo::find(std::string_view valueName) const {
	const auto it = std::find_if(values.begin(), values.end(), [&](const EnumValue& entry) { return entry.name == valueName; });
	return it != values.end() ? &*it : nullptr;
}

const FieldInfo* TypeInfo::findField(std::string_view fieldName) const {
	const auto it = std::find_if(fields.begin(), fields.end(), [&](const FieldInfo& field) { return field.name == fieldName; });
	return it != fields.end() ? &*it : nullptr;
}

void Reflection::registerType(TypeInfo type) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	claim(r, r.types, std::move(type), "tipi");
}

void Reflection::registerEnum(EnumInfo info) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	claim(r, r.enums, std::move(info), "enum'u");
}

size_t Scripting::Internal::unregisterReflection(ModuleId id) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	return removeOwned(r.types, id) + removeOwned(r.enums, id);
}

const TypeInfo* Reflection::findType(std::string_view name) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	const auto it = r.types.find(name);
	return it != r.types.end() ? it->second.info.get() : nullptr;
}

const EnumInfo* Reflection::findEnum(std::string_view name) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	const auto it = r.enums.find(name);
	return it != r.enums.end() ? it->second.info.get() : nullptr;
}

std::vector<const TypeInfo*> Reflection::getTypes() {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	std::vector<const TypeInfo*> result;
	result.reserve(r.types.size());
	for (const auto& [name, entry] : r.types)
		result.push_back(entry.info.get());
	return result;
}

std::string Reflection::makeTypeName(const char* compilerTypeName) {
	// MSVC: "class Rotator", "struct Oyun::Kapi", "enum Catalyst::LightType", "class Tur<class Ic>"
	std::string name = compilerTypeName ? compilerTypeName : "";
	for (std::string_view prefix : { std::string_view("class "), std::string_view("struct "), std::string_view("enum ") }) {
		for (size_t position = name.find(prefix); position != std::string::npos; position = name.find(prefix, position))
			name.erase(position, prefix.size());
	}
	return name;
}
