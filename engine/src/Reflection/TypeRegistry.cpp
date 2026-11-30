#include "Catalyst/Reflection.h"
#include "Core/Log/EngineLog.h"
#include "Reflection/BuiltinTypes.h"
#include "Scripting/ScriptRegistry.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <type_traits>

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

namespace {
	template<typename T>
	bool clampNumber(void* value, const FieldAttributes& attributes) {
		T& number = *static_cast<T*>(value);
		const T before = number;
		if (attributes.hasRange && attributes.rangeMax > attributes.rangeMin) {
			const double clamped = std::clamp(static_cast<double>(number), static_cast<double>(attributes.rangeMin), static_cast<double>(attributes.rangeMax));
			number = static_cast<T>(clamped);
		}
		if (attributes.hasMinimum && static_cast<double>(number) < static_cast<double>(attributes.minimum)) {
			if constexpr (std::is_unsigned_v<T>)
				number = attributes.minimum <= 0.0f ? T(0) : static_cast<T>(attributes.minimum);
			else
				number = static_cast<T>(attributes.minimum);
		}
		return number != before;
	}

	bool clampScalar(FieldKind kind, void* value, const FieldAttributes& attributes) {
		switch (kind) {
		case FieldKind::Int: return clampNumber<int32_t>(value, attributes);
		case FieldKind::UInt: return clampNumber<uint32_t>(value, attributes);
		case FieldKind::Int64: return clampNumber<int64_t>(value, attributes);
		case FieldKind::UInt64: return clampNumber<uint64_t>(value, attributes);
		case FieldKind::Float: return clampNumber<float>(value, attributes);
		case FieldKind::Double: return clampNumber<double>(value, attributes);
		default: return false;
		}
	}
}

bool Reflection::clampToAttributes(const FieldInfo& field, void* fieldAddress) {
	const FieldAttributes& attributes = field.attributes;
	if (!attributes.hasRange && !attributes.hasMinimum)
		return false;
	if (field.kind != FieldKind::Array)
		return clampScalar(field.kind, fieldAddress, attributes);
	bool changed = false;
	const size_t count = field.array.getSize(fieldAddress);
	for (size_t i = 0; i < count; ++i)
		changed |= clampScalar(field.elementKind, field.array.getElement(fieldAddress, i), attributes);
	return changed;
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
