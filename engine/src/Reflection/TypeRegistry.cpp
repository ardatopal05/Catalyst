#include "Catalyst/Reflection.h"
#include "Reflection/BuiltinTypes.h"

#include <algorithm>
#include <map>
#include <mutex>

using namespace Catalyst;
using namespace Catalyst::Reflection;

namespace {
	struct Registry {
		std::recursive_mutex mutex;
		// İsimle sıralı (editörde listeler kararlı olsun). unique_ptr: dönen pointer'lar yeniden kayıtta bile geçerli
		// kalmasın diye değil, map yeniden düzenlenince adres değişmesin diye; yeniden kayıt yeni nesne oluşturur.
		std::map<std::string, std::unique_ptr<TypeInfo>, std::less<>> types;
		std::map<std::string, std::unique_ptr<EnumInfo>, std::less<>> enums;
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
		registerBuiltinTypes();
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
	const std::string name = type.name;
	r.types[name] = std::make_unique<TypeInfo>(std::move(type));
}

void Reflection::registerEnum(EnumInfo info) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	const std::string name = info.name;
	r.enums[name] = std::make_unique<EnumInfo>(std::move(info));
}

const TypeInfo* Reflection::findType(std::string_view name) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	const auto it = r.types.find(name);
	return it != r.types.end() ? it->second.get() : nullptr;
}

const EnumInfo* Reflection::findEnum(std::string_view name) {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	const auto it = r.enums.find(name);
	return it != r.enums.end() ? it->second.get() : nullptr;
}

std::vector<const TypeInfo*> Reflection::getTypes() {
	Registry& r = registry();
	std::lock_guard lock(r.mutex);
	ensureBuiltins(r);
	std::vector<const TypeInfo*> result;
	result.reserve(r.types.size());
	for (const auto& [name, type] : r.types)
		result.push_back(type.get());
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
