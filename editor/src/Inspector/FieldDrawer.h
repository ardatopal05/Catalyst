#pragma once
#include <Catalyst.h>

namespace Catalyst::Editor {
	// Bir düzenlemenin durumu (undo için): bir sürükleme başladığında "activated", bittiğinde (ya da tek tıklık bir
	// değişiklikte) "committed". Inspector anlık görüntüyü activated'da alır, committed'da komutu oluşturur.
	struct EditResult {
		bool changed = false;
		bool activated = false;
		bool committed = false;

		EditResult& operator|=(const EditResult& other) {
			changed |= other.changed;
			activated |= other.activated;
			committed |= other.committed;
			return *this;
		}
		// Az önce çizilen ImGui widget'ının durumunu ekler.
		void track(bool changedNow);
	};

	struct FieldContext {
		Scene* scene = nullptr;
		AssetManager* assets = nullptr;
		// Prefab örneğinde override edilen alanlar ("Bileşen.alan") ve çizilen bileşenin öneki ("Light."): işaretlenir.
		const std::vector<std::string>* overridden = nullptr;
		std::string overridePrefix;
		bool isOverridden(const std::string& field) const {
			if (!overridden)
				return false;
			const std::string key = overridePrefix + field;
			for (const std::string& entry : *overridden) {
				if (entry == key)
					return true;
			}
			return false;
		}
	};

	// Reflection'dan alanları otomatik çizer (roadmap 7.3 Inspector): tipine göre uygun widget, Range/Tooltip/
	// HideInInspector/ReadOnly özellikleri, enum'lar isimleriyle, asset ve entity alanlarına sürükle-bırak.
	// Bir özellik tablosunun (Gui::beginProperties) içinde çağrılır.
	EditResult drawFields(const Reflection::TypeInfo& type, void* object, const FieldContext& context);
	EditResult drawField(const Reflection::FieldInfo& field, void* object, const FieldContext& context);

	// Tek tek değer widget'ları (özel inspector'lar da kullanır).
	EditResult drawAssetField(const char* id, UUID& value, AssetType type, const FieldContext& context);
	EditResult drawEntityField(const char* id, Entity& value, const FieldContext& context);
	EditResult drawVector3(const char* id, Vector3& value, float speed = 0.05f, float resetValue = 0.0f);
	// Eğri: küçük önizleme; tıklayınca eğri düzenleyicisi (Inspector/CurveEditor.cpp).
	EditResult drawCurveField(const char* id, AnimationCurve& curve);

	// Materyal asset'inin Inspector'ı (Inspector/MaterialInspector.cpp): değişiklikler hemen .cmat dosyasına yazılır.
	void drawMaterialInspector(UUID material, const FieldContext& context);
}
