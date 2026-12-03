#pragma once
#include "Catalyst/AnimationCurve.h"
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"
#include "Catalyst/Scene/Behaviour.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/UUID.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

// Tip bilgisi: bir tipin alanlarının isimleri, tipleri ve yerleri. Serialization, Inspector, undo/redo ve hot reload
// bunu gezer; bir bileşen ya da script için ayrıca kayıt/okuma kodu yazılmaz.
//
// Oyun kodu bunu yazmaz: script'lerin public alanları CatalystHeaderTool'un ürettiği kodla kaydedilir
// (bkz. Catalyst/ScriptAttributes.h). Motorun bileşenleri elle kaydedilir:
//
//   Reflection::reflect<Light>("Light")
//       .field("type", &Light::type)
//       .field("intensity", &Light::intensity, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true });
namespace Catalyst::Reflection {
	enum class FieldKind : uint8_t {
		Bool, Int, UInt, Int64, UInt64, Float, Double, String,
		Vector2, Vector3, Vector4, Quaternion, Color, UUID,
		Enum, Entity, Texture, Mesh, Material,
		Array,	// std::vector<eleman>; eleman dizi olamaz
		Prefab,
		AudioClip,
		AnimationClip,
		Curve,		// AnimationCurve
		Font,
	};

	// Sayı alanlarının sınırları Inspector'da kesindir (yazılan değer de sınırlanır) ve dosyadan okunan değere de uygulanır.
	struct FieldAttributes {
		float rangeMin = 0.0f;		// CATALYST_RANGE(min, max): kaydırıcı
		float rangeMax = 0.0f;
		bool hasRange = false;
		float minimum = 0.0f;		// CATALYST_MIN(x): alt sınır (üst sınırı olmayan alanlar: menzil, yoğunluk, boyut)
		bool hasMinimum = false;
		bool hideInInspector = false;
		bool readOnly = false;
		bool multiline = false;		// metin alanı: çok satırlı kutu
		std::string tooltip;
	};

	// std::vector alanlarına tip bilmeden erişim.
	struct ArrayAccessor {
		size_t (*getSize)(const void* array) = nullptr;
		void (*resize)(void* array, size_t size) = nullptr;
		void* (*getElement)(void* array, size_t index) = nullptr;
		const void* (*getElementConst)(const void* array, size_t index) = nullptr;
	};

	struct FieldInfo {
		std::string name;
		FieldKind kind = FieldKind::Int;
		size_t offset = 0;
		size_t size = 0;					// bayt (enum'larda alttaki tamsayının boyutu)
		std::string enumName;				// Enum (ya da Enum dizisi)
		FieldKind elementKind = FieldKind::Int;	// Array
		size_t elementSize = 0;
		ArrayAccessor array;
		FieldAttributes attributes;

		void* getAddress(void* object) const { return static_cast<std::byte*>(object) + offset; }
		const void* getAddress(const void* object) const { return static_cast<const std::byte*>(object) + offset; }
	};

	struct EnumValue {
		std::string name;
		int64_t value = 0;
	};

	struct EnumInfo {
		std::string name;
		std::vector<EnumValue> values;
		CATALYST_API const EnumValue* find(int64_t value) const;
		CATALYST_API const EnumValue* find(std::string_view name) const;
	};

	enum class TypeKind : uint8_t { Component, Behaviour, Struct };

	struct TypeInfo {
		std::string name;
		TypeKind kind = TypeKind::Struct;
		uint32_t version = 1;	// şema sürümü: alanlar değişince artar, eski dosyalar yükseltilir
		std::vector<FieldInfo> fields;
		CATALYST_API const FieldInfo* findField(std::string_view name) const;
	};

	// Alanın değerini (dizilerde her elemanı) özelliklerindeki sınırlara çeker: range ve minimum. Yalnızca sayı alanları
	// (int, unsigned, int64, float, double). Değer değiştiyse true.
	CATALYST_API bool clampToAttributes(const FieldInfo& field, void* fieldAddress);

	// Aynı isimle yeniden kaydetmek öncekinin yerini alır (hot reload).
	CATALYST_API void registerType(TypeInfo type);
	CATALYST_API void registerEnum(EnumInfo info);
	CATALYST_API const TypeInfo* findType(std::string_view name);
	CATALYST_API const EnumInfo* findEnum(std::string_view name);
	CATALYST_API std::vector<const TypeInfo*> getTypes();
	// "enum class Oyun::Mod" -> "Oyun::Mod"
	CATALYST_API std::string makeTypeName(const char* compilerTypeName);

	template<typename E>
	std::string getEnumName() {
		static_assert(std::is_enum_v<E>);
		return makeTypeName(typeid(E).name());
	}

	namespace Detail {
		template<typename T>
		struct IsVector : std::false_type {};
		template<typename T, typename A>
		struct IsVector<std::vector<T, A>> : std::true_type {
			using Element = T;
		};
		template<typename>
		inline constexpr bool AlwaysFalse = false;

		template<typename M>
		bool describeScalar(FieldInfo& info) {
			info.size = sizeof(M);
			if constexpr (std::is_same_v<M, bool>) info.kind = FieldKind::Bool;
			else if constexpr (std::is_enum_v<M>) {
				info.kind = FieldKind::Enum;
				info.enumName = getEnumName<M>();
			}
			else if constexpr (std::is_same_v<M, int32_t>) info.kind = FieldKind::Int;
			else if constexpr (std::is_same_v<M, uint32_t>) info.kind = FieldKind::UInt;
			else if constexpr (std::is_same_v<M, int64_t>) info.kind = FieldKind::Int64;
			else if constexpr (std::is_same_v<M, uint64_t>) info.kind = FieldKind::UInt64;
			else if constexpr (std::is_same_v<M, float>) info.kind = FieldKind::Float;
			else if constexpr (std::is_same_v<M, double>) info.kind = FieldKind::Double;
			else if constexpr (std::is_same_v<M, std::string>) info.kind = FieldKind::String;
			else if constexpr (std::is_same_v<M, Vector2>) info.kind = FieldKind::Vector2;
			else if constexpr (std::is_same_v<M, Vector3>) info.kind = FieldKind::Vector3;
			else if constexpr (std::is_same_v<M, Vector4>) info.kind = FieldKind::Vector4;
			else if constexpr (std::is_same_v<M, Quaternion>) info.kind = FieldKind::Quaternion;
			else if constexpr (std::is_same_v<M, Color>) info.kind = FieldKind::Color;
			else if constexpr (std::is_same_v<M, UUID>) info.kind = FieldKind::UUID;
			else if constexpr (std::is_same_v<M, Entity>) info.kind = FieldKind::Entity;
			else if constexpr (std::is_same_v<M, Texture>) info.kind = FieldKind::Texture;
			else if constexpr (std::is_same_v<M, Mesh>) info.kind = FieldKind::Mesh;
			else if constexpr (std::is_same_v<M, Material>) info.kind = FieldKind::Material;
			else if constexpr (std::is_same_v<M, Prefab>) info.kind = FieldKind::Prefab;
			else if constexpr (std::is_same_v<M, AudioClip>) info.kind = FieldKind::AudioClip;
			else if constexpr (std::is_same_v<M, AnimationClip>) info.kind = FieldKind::AnimationClip;
			else if constexpr (std::is_same_v<M, AnimationCurve>) info.kind = FieldKind::Curve;
			else if constexpr (std::is_same_v<M, Font>) info.kind = FieldKind::Font;
			else
				static_assert(AlwaysFalse<M>, "Bu alan tipi kaydedilemez (bkz. Catalyst/ScriptAttributes.h'taki liste).");
			return true;
		}

		template<typename M>
		void describe(FieldInfo& info) {
			if constexpr (IsVector<M>::value) {
				using E = typename IsVector<M>::Element;
				static_assert(!IsVector<E>::value, "İç içe std::vector alanları kaydedilemez.");
				FieldInfo element;
				describeScalar<E>(element);
				info.kind = FieldKind::Array;
				info.size = sizeof(M);
				info.elementKind = element.kind;
				info.elementSize = sizeof(E);
				info.enumName = element.enumName;
				info.array.getSize = [](const void* array) { return static_cast<const M*>(array)->size(); };
				info.array.resize = [](void* array, size_t size) { static_cast<M*>(array)->resize(size); };
				info.array.getElement = [](void* array, size_t index) -> void* { return &(*static_cast<M*>(array))[index]; };
				info.array.getElementConst = [](const void* array, size_t index) -> const void* { return &(*static_cast<const M*>(array))[index]; };
			}
			else {
				describeScalar<M>(info);
			}
		}
	}

	// Bir tipin alanlarını kaydeder; ifadenin sonunda (geçici nesne yok olurken) kayıt defterine yazılır.
	template<typename T>
	class TypeBuilder {
	public:
		TypeBuilder(std::string name, TypeKind kind, uint32_t version) {
			m_type.name = std::move(name);
			m_type.kind = kind;
			m_type.version = version;
		}
		TypeBuilder(const TypeBuilder&) = delete;
		TypeBuilder& operator=(const TypeBuilder&) = delete;
		~TypeBuilder() { registerType(std::move(m_type)); }

		template<typename M>
		TypeBuilder& field(std::string name, M T::* member, FieldAttributes attributes = {}) {
			FieldInfo info;
			info.name = std::move(name);
			info.attributes = std::move(attributes);
			// Alanın nesne içindeki yeri, örnek bir nesne üzerinden (sanal fonksiyonlu tiplerde de doğru). Behaviour'larda
			// Behaviour alt nesnesine göre: motor script'lere Behaviour* üzerinden erişir (çoklu kalıtımda da doğru).
			const T& sample = getSample();
			const std::byte* base = reinterpret_cast<const std::byte*>(&sample);
			if constexpr (std::is_base_of_v<Behaviour, T>)
				base = reinterpret_cast<const std::byte*>(static_cast<const Behaviour*>(&sample));
			info.offset = static_cast<size_t>(reinterpret_cast<const std::byte*>(&(sample.*member)) - base);
			Detail::describe<M>(info);
			m_type.fields.push_back(std::move(info));
			return *this;
		}
	private:
		const T& getSample() {
			if (!m_sample)
				m_sample = std::make_unique<T>();
			return *m_sample;
		}

		TypeInfo m_type;
		std::unique_ptr<T> m_sample;
	};

	template<typename T>
	TypeBuilder<T> reflect(std::string name, TypeKind kind = TypeKind::Component, uint32_t version = 1) {
		return TypeBuilder<T>(std::move(name), kind, version);
	}

	// Bir Behaviour: adı, sahne dosyalarında ve addComponent'te kullanılan Behaviour adıdır; aynı zamanda tip
	// isimle oluşturulabilsin diye kaydedilir (sahne yüklenirken).
	template<typename T>
	TypeBuilder<T> reflectBehaviour(uint32_t version = 1) {
		return TypeBuilder<T>(Catalyst::Detail::behaviourTypeOf<T>().name, TypeKind::Behaviour, version);
	}

	template<typename E>
	void reflectEnum(std::initializer_list<std::pair<const char*, E>> values) {
		EnumInfo info;
		info.name = getEnumName<E>();
		for (const auto& [name, value] : values)
			info.values.push_back({ name, static_cast<int64_t>(value) });
		registerEnum(std::move(info));
	}
}
