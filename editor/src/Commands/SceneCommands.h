#pragma once
#include "Commands/Command.h"

#include <Catalyst.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Bir bileşenin adresi: yerleşik bileşen (tip adı) ya da Behaviour (entity'deki sırası).
	struct ComponentRef {
		std::string type;		// "Transform", "Light", "Rotator"...
		bool behaviour = false;
		size_t index = 0;		// behaviour'larda entity'deki sırası

		bool operator==(const ComponentRef&) const = default;
	};

	// Bileşenin verisi YAML olarak (undo için önce/sonra anlık görüntüleri). Behaviour'larda enabled bayrağı da dahil.
	std::string captureComponent(Entity entity, const ComponentRef& component);
	void applyComponent(Entity entity, const ComponentRef& component, const std::string& data);
	// Bileşenin nesnesi ve reflection tipi (yoksa nullptr).
	void* resolveComponent(Entity entity, const ComponentRef& component, const Reflection::TypeInfo** type = nullptr);

	// Entity'lerin (alt ağaçlarıyla) sahneye girmesi ya da çıkması: oluştur, sil, çoğalt, yapıştır. Silinenler metin
	// olarak saklanır ve aynı kimliklerle, eski yerlerine (parent + kardeş sırası) geri konur.
	class EntityPresenceCommand final : public Command {
	public:
		// Sahneye az önce eklenmiş entity'ler (ör. Hierarchy'nin "Oluştur" menüsü): ilk execute bir şey yapmaz.
		static std::unique_ptr<EntityPresenceCommand> created(std::string name, const std::vector<Entity>& roots);
		// Silinecek entity'ler (birbirinin altında olanlar ayıklanır).
		static std::unique_ptr<EntityPresenceCommand> deleted(std::string name, const std::vector<Entity>& entities);

		std::string getName() const override { return m_name; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		struct Record {
			UUID id;
			std::string text;	// SceneSerializer::serializeEntities
			size_t siblingIndex = 0;
		};
		void insert(EditorContext& context);
		void remove(EditorContext& context);

		std::string m_name;
		std::vector<Record> m_records;	// kardeş sırasına göre (geri koyarken sıralar geçerli kalsın)
		bool m_createOnExecute = true;
		bool m_firstExecute = true;
	};

	// Entity'leri başka bir parent'ın altına (ya da köke) taşır; dünyadaki yerleri korunur. insertIndex verilirse yeni
	// kardeşleri arasında o sıraya konur (Hierarchy'de iki satırın arasına bırakma).
	class ReparentCommand final : public Command {
	public:
		ReparentCommand(std::vector<UUID> entities, UUID newParent, std::optional<size_t> insertIndex);
		std::string getName() const override { return "Taşı"; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		struct State {
			UUID parent;
			size_t index = 0;
			std::string transform;
		};
		std::vector<UUID> m_entities;
		UUID m_newParent;
		std::optional<size_t> m_insertIndex;
		std::vector<State> m_before, m_after;
		bool m_captured = false;
	};

	// Entity'nin adı, etiketi, aktifliği ve katmanı.
	struct EntityHeader {
		std::string name;
		std::string tag;
		bool active = true;
		int layer = 0;
		bool operator==(const EntityHeader&) const = default;
		static EntityHeader capture(Entity entity) { return { entity.getName(), entity.getTag(), entity.isActive(), entity.getLayer() }; }
		void apply(Entity entity) const {
			entity.setName(name);
			entity.setTag(tag);
			entity.setActive(active);
			entity.setLayer(layer);
		}
	};

	class EntityHeaderCommand final : public Command {
	public:
		EntityHeaderCommand(std::string name, UUID entity, EntityHeader before, EntityHeader after)
			: m_name(std::move(name)), m_entity(entity), m_before(std::move(before)), m_after(std::move(after)) {}
		std::string getName() const override { return m_name; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		std::string m_name;
		UUID m_entity;
		EntityHeader m_before, m_after;
	};

	// Bir bileşenin alanlarının değişmesi (Inspector, gizmo). Önce/sonra anlık görüntüleri: bir sürükleme tek adımdır.
	class ComponentDataCommand final : public Command {
	public:
		ComponentDataCommand(std::string name, UUID entity, ComponentRef component, std::string before, std::string after)
			: m_name(std::move(name)), m_entity(entity), m_component(std::move(component)), m_before(std::move(before)), m_after(std::move(after)) {}
		std::string getName() const override { return m_name; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		std::string m_name;
		UUID m_entity;
		ComponentRef m_component;
		std::string m_before, m_after;
	};

	// Aynı anda birden çok entity'nin Transform'u (gizmo ile çoklu seçim).
	class TransformsCommand final : public Command {
	public:
		struct Change {
			UUID entity;
			std::string before, after;
		};
		explicit TransformsCommand(std::vector<Change> changes) : m_changes(std::move(changes)) {}
		std::string getName() const override { return "Transform"; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		std::vector<Change> m_changes;
	};

	// Entity'lerin prefab bağlantısı: prefab oluşturunca bağlanır, "bağlantıyı kopar"da kalkar. Önce/sonra durumları.
	class PrefabLinkCommand final : public Command {
	public:
		struct Link {
			UUID entity = UUID::invalid();
			bool linked = false;
			UUID prefab = UUID::invalid(), instance = UUID::invalid(), source = UUID::invalid();
		};
		// root ve alt ağacının bağlantıları.
		static std::vector<Link> capture(Entity root);

		PrefabLinkCommand(std::string name, std::vector<Link> before, std::vector<Link> after)
			: m_name(std::move(name)), m_before(std::move(before)), m_after(std::move(after)) {}
		std::string getName() const override { return m_name; }
		void execute(EditorContext& context) override { apply(context, m_after); }
		void undo(EditorContext& context) override { apply(context, m_before); }
	private:
		static void apply(EditorContext& context, const std::vector<Link>& links);
		std::string m_name;
		std::vector<Link> m_before, m_after;
	};

	// Bir alt ağacı metinden yeniden kurar (prefab'a geri dönme): önce/sonra metinleri (SceneSerializer::serializeEntities).
	// İlk execute bir şey yapmaz (değişiklik yapılmış olarak gelir).
	class SubtreeReplaceCommand final : public Command {
	public:
		SubtreeReplaceCommand(std::string name, UUID root, std::string before, std::string after)
			: m_name(std::move(name)), m_root(root), m_before(std::move(before)), m_after(std::move(after)) {}
		std::string getName() const override { return m_name; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override { replace(context, m_before); }
	private:
		void replace(EditorContext& context, const std::string& text);
		std::string m_name;
		UUID m_root;
		std::string m_before, m_after;
		bool m_firstExecute = true;
	};

	// Add Component (yerleşik bileşen ya da Behaviour, adıyla).
	class AddComponentCommand final : public Command {
	public:
		AddComponentCommand(UUID entity, std::string type, bool behaviour) : m_entity(entity), m_type(std::move(type)), m_behaviour(behaviour) {}
		std::string getName() const override { return "Bileşen ekle: " + m_type; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		UUID m_entity;
		std::string m_type;
		bool m_behaviour;
		size_t m_index = 0;	// eklenen Behaviour'un sırası
		bool m_addedRect = false;	// arayüz bileşeni için RectTransform da eklendi
	};

	class RemoveComponentCommand final : public Command {
	public:
		RemoveComponentCommand(UUID entity, ComponentRef component) : m_entity(entity), m_component(std::move(component)) {}
		std::string getName() const override { return "Bileşeni kaldır: " + m_component.type; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		UUID m_entity;
		ComponentRef m_component;
		std::string m_data;
	};

	// Behaviour'un Inspector'daki sırası.
	class MoveBehaviourCommand final : public Command {
	public:
		MoveBehaviourCommand(UUID entity, size_t from, size_t to) : m_entity(entity), m_from(from), m_to(to) {}
		std::string getName() const override { return "Bileşeni taşı"; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		UUID m_entity;
		size_t m_from, m_to;
	};

	// Sahnenin ortam ayarları (Environment).
	class EnvironmentCommand final : public Command {
	public:
		EnvironmentCommand(Environment before, Environment after) : m_before(before), m_after(after) {}
		std::string getName() const override { return "Ortam ışığı"; }
		void execute(EditorContext& context) override;
		void undo(EditorContext& context) override;
	private:
		Environment m_before, m_after;
	};
}
