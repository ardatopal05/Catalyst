#pragma once
#include "Commands/SceneCommands.h"
#include "Inspector/FieldDrawer.h"
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace Catalyst::Editor {
	// Seçili entity'nin bileşenleri ya da seçili asset'in ayarları (roadmap 7.3). Bileşenler reflection'dan otomatik
	// çizilir; Transform, Light ve Camera'nın özel görünümü var (Unity'deki CustomEditor karşılığı). Her değişiklik bir
	// komuttur: bir sürükleme tek bir undo adımı. Play'deyken değişiklikler doğrudan uygulanır (Stop'ta atılır).
	class InspectorPanel final : public Panel {
	public:
		InspectorPanel() : Panel("Inspector", "Inspector", ICON_FA_CIRCLE_INFO) {}
		void onImGuiRender(EditorContext& context) override;
	private:
		void drawEntity(EditorContext& context, Entity entity);
		void drawHeader(EditorContext& context, Entity entity);
		void drawComponent(EditorContext& context, Entity entity, const ComponentRef& component, const char* icon, bool removable,
			size_t behaviourCount);
		EditResult drawComponentBody(EditorContext& context, Entity entity, const ComponentRef& component, void* object,
			const Reflection::TypeInfo* type, const FieldContext& fields);
		EditResult drawTransform(Entity entity, Transform& transform);
		void drawAddComponent(EditorContext& context, Entity entity);
		// Bileşenin alanlarının altında: durum ve uyarılar (AudioListener, oyun çalışırken AudioSource).
		void drawComponentStatus(EditorContext& context, Entity entity, const ComponentRef& component);
		void drawAsset(EditorContext& context, UUID id);

		// Düzenleme başlayınca alınan anlık görüntü (bileşen anahtarı -> YAML); düzenleme bitince komut olur.
		std::unordered_map<std::string, std::string> m_pending;
		// Transform'un Euler açıları: quaternion'dan her frame yeniden hesaplanırsa 90°'nin üstünde değerler sıçrar
		// (Unity'deki "localEulerAnglesHint" gibi).
		struct EulerHint {
			Vector3 euler;
			Quaternion rotation;	// euler'in hesaplandığı dönüş: farklıysa dışarıdan değişmiş
			bool valid = false;
		};
		std::unordered_map<UUID, EulerHint> m_eulerHints;
		// "Değerleri kopyala": bileşen tipi + YAML
		std::string m_copiedType, m_copiedData;
		// Ad / etiket düzenleme kutuları
		UUID m_headerEntity = UUID::invalid();
		std::string m_nameBuffer, m_tagBuffer;
		std::string m_addFilter;
		// Seçili entity bir prefab örneğinin parçasıysa: override edilen özellikleri ve örneğin override'ı var mı (her frame).
		std::vector<std::string> m_overridden;
		bool m_instanceHasOverrides = false;
		// Fark hesabı pahalı (örneğin bütün entity'leri): yalnızca değişince yenilenir.
		UUID m_overrideEntity = UUID::invalid();
		uint64_t m_overrideHistory = 0, m_overrideAssets = 0;
		double m_overrideTime = -1.0;
		bool isOverridden(const std::string& property) const {
			return std::find(m_overridden.begin(), m_overridden.end(), property) != m_overridden.end();
		}
	};
}
