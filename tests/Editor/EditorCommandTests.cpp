#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Commands/SceneCommands.h"
#include "EditorContext.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"

using namespace Catalyst;
using namespace Catalyst::Editor;

// Editörün undo/redo'su (roadmap 7.2): her komut geri alınınca sahne bayt bayt eski haline döner.

namespace EditorCommandTestTypes {
	class Spinner : public Behaviour {
	public:
		float speed = 10.0f;
		Entity target;
	};

	void registerTypes() {
		Reflection::reflectBehaviour<Spinner>().field("speed", &Spinner::speed).field("target", &Spinner::target);
	}

	struct Fixture {
		EditorContext context;
		Fixture() {
			registerTypes();
			context.editScene = std::make_unique<Scene>("Test");
			Scene& scene = *context.editScene;
			const Entity a = scene.createEntity("A");
			const Entity b = scene.createEntity("B");
			scene.createEntity("B1", b);
			scene.createEntity("B2", b);
			a.addComponent<Light>().intensity = 3.0f;
			b.addComponent<Spinner>().target = a;
			b.getTransform().position = { 1.0f, 2.0f, 3.0f };
		}
		Scene& scene() { return *context.editScene; }
		std::string text() { return SceneSerializer::serialize(scene()); }
		// Komut çalışır, sahne değişir; undo eski metne, redo yeni metne döner.
		void checkUndoRedo(std::unique_ptr<Command> command) {
			const std::string before = text();
			context.execute(std::move(command));
			const std::string after = text();
			CHECK(after != before);
			REQUIRE(context.history.undo(context));
			CHECK(text() == before);
			REQUIRE(context.history.redo(context));
			CHECK(text() == after);
		}
	};
}

using namespace EditorCommandTestTypes;

TEST_SUITE("EditorCommands") {
	TEST_CASE("silinen alt ağaç undo ile aynı kimliklerle ve yerinde geri gelir") {
		Fixture f;
		const Entity b = f.scene().findByName("B");
		f.checkUndoRedo(EntityPresenceCommand::deleted("Sil", { b, b.getChild(0) }));	// çocuk zaten B'nin altında: ayıklanır
		CHECK_FALSE(f.scene().findByName("B").isValid());
		f.context.history.undo(f.context);
		const Entity restored = f.scene().findByName("B");
		REQUIRE(restored.isValid());
		CHECK(restored.getChildCount() == 2);
		CHECK(restored.getComponent<Spinner>()->target == f.scene().findByName("A"));
		CHECK(f.context.selection.isSelected(restored.getID()));
	}

	TEST_CASE("oluşturma kaydı: ilk execute bir şey yapmaz, undo siler, redo geri getirir") {
		Fixture f;
		const std::string before = f.text();
		const Entity cube = f.scene().createPrimitive(PrimitiveType::Cube);
		const UUID id = cube.getID();
		const std::string created = f.text();
		f.context.execute(EntityPresenceCommand::created("Oluştur", { cube }));
		CHECK(f.text() == created);
		CHECK(f.context.selection.getPrimary() == id);
		f.context.history.undo(f.context);
		CHECK(f.text() == before);
		f.context.history.redo(f.context);
		CHECK(f.text() == created);
	}

	TEST_CASE("taşıma: dünyadaki konum korunur, undo eski parent'a ve sıraya döner") {
		Fixture f;
		const Entity a = f.scene().findByName("A");
		const Entity b1 = f.scene().findByName("B1");
		const Vector3 world = b1.getTransform().getWorldPosition();
		f.checkUndoRedo(std::make_unique<ReparentCommand>(std::vector<UUID>{ b1.getID() }, a.getID(), std::nullopt));
		CHECK(b1.getParent() == a);
		CHECK((b1.getTransform().getWorldPosition() - world).length() < 1.0e-4f);
		// Köke, belirli bir sıraya
		f.checkUndoRedo(std::make_unique<ReparentCommand>(std::vector<UUID>{ b1.getID() }, UUID::invalid(), size_t(0)));
		CHECK(f.scene().getRootEntities().front() == b1);
	}

	TEST_CASE("bileşen verisi, ad/aktiflik, ortam") {
		Fixture f;
		const Entity a = f.scene().findByName("A");
		const ComponentRef light{ "Light" };
		const std::string before = captureComponent(a, light);
		a.getComponent<Light>()->intensity = 7.5f;
		const std::string after = captureComponent(a, light);
		a.getComponent<Light>()->intensity = 3.0f;
		f.checkUndoRedo(std::make_unique<ComponentDataCommand>("Light", a.getID(), light, before, after));
		CHECK(a.getComponent<Light>()->intensity == 7.5f);

		EntityHeader header = EntityHeader::capture(a);
		EntityHeader renamed = header;
		renamed.name = "Lamba";
		renamed.active = false;
		f.checkUndoRedo(std::make_unique<EntityHeaderCommand>("Yeniden adlandır", a.getID(), header, renamed));
		CHECK(a.getName() == "Lamba");
		CHECK_FALSE(a.isActive());

		Environment environment = f.scene().getEnvironment();
		Environment brighter = environment;
		brighter.ambientIntensity = 1.5f;
		f.checkUndoRedo(std::make_unique<EnvironmentCommand>(environment, brighter));
	}

	TEST_CASE("bileşen ekle / kaldır (yerleşik ve script, sırası ve verisiyle)") {
		Fixture f;
		const Entity a = f.scene().findByName("A");
		const Entity b = f.scene().findByName("B");
		f.checkUndoRedo(std::make_unique<AddComponentCommand>(a.getID(), "Camera", false));
		CHECK(a.hasComponent<Camera>());
		f.checkUndoRedo(std::make_unique<AddComponentCommand>(b.getID(), Detail::behaviourTypeOf<Spinner>().name, true));
		CHECK(SceneHost::getBehaviourCount(b) == 2);

		// İlk script'i (verisiyle) kaldır: undo aynı sıraya ve aynı değerlerle geri koyar.
		static_cast<Spinner*>(SceneHost::getBehaviour(b, 0))->speed = 42.0f;
		f.checkUndoRedo(std::make_unique<RemoveComponentCommand>(b.getID(), ComponentRef{ Detail::behaviourTypeOf<Spinner>().name, true, 0 }));
		f.context.history.undo(f.context);
		CHECK(static_cast<Spinner*>(SceneHost::getBehaviour(b, 0))->speed == 42.0f);
		f.checkUndoRedo(std::make_unique<RemoveComponentCommand>(a.getID(), ComponentRef{ "Light" }));
	}

	TEST_CASE("geçmiş: kaydedilme noktası, redo dalının atılması, sınır") {
		Fixture f;
		CHECK_FALSE(f.context.history.isDirty());
		const Entity a = f.scene().findByName("A");
		EntityHeader header = EntityHeader::capture(a);
		EntityHeader renamed = header;
		renamed.name = "X";
		f.context.execute(std::make_unique<EntityHeaderCommand>("Ad", a.getID(), header, renamed));
		CHECK(f.context.history.isDirty());
		f.context.history.markSaved();
		CHECK_FALSE(f.context.history.isDirty());
		f.context.history.undo(f.context);
		CHECK(f.context.history.isDirty());
		// Kaydedilen nokta redo dalındaydı: yeni bir komut onu atar, artık hep kirli.
		renamed.name = "Y";
		f.context.execute(std::make_unique<EntityHeaderCommand>("Ad", a.getID(), header, renamed));
		CHECK_FALSE(f.context.history.canRedo());
		CHECK(f.context.history.isDirty());
		for (size_t i = 0; i < CommandHistory::MaxCommands + 10; ++i)
			f.context.execute(std::make_unique<EnvironmentCommand>(Environment{}, Environment{}));
		size_t undos = 0;
		while (f.context.history.undo(f.context))
			++undos;
		CHECK(undos == CommandHistory::MaxCommands);
	}
}
