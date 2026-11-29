#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace Catalyst;

namespace {
	std::vector<std::string>& events() {
		static std::vector<std::string> list;
		return list;
	}

	class Recorder : public Behaviour {
	public:
		std::string label = "R";
		int updates = 0;
		void onCreate() override { events().push_back(label + ".create"); }
		void onStart() override { events().push_back(label + ".start"); }
		void onUpdate(Timestep) override {
			++updates;
			events().push_back(label + ".update");
		}
		void onDestroy() override { events().push_back(label + ".destroy"); }
	};

	class Mover : public Behaviour {
	public:
		float speed = 2.0f;
		void onUpdate(Timestep ts) override { getTransform().translate(Vector3::right * speed * ts, Space::World); }
	};

	class Enemy : public Behaviour {
	public:
		int health = 10;
	};
	class Boss : public Enemy {};

	// Kendini ve başka bir entity'yi güncelleme sırasında silen Behaviour.
	class SelfDestruct : public Behaviour {
	public:
		Entity other;
		void onUpdate(Timestep) override {
			getScene().destroy(other);
			getScene().destroy(getEntity());
			// Silme frame sonuna ertelenir: bu frame içinde hâlâ geçerli.
			events().push_back(getEntity().isValid() && other.isValid() ? "still-valid" : "invalid");
		}
		void onDestroy() override { events().push_back("self-destruct.destroy"); }
	};

	// Güncelleme sırasında kendini kaldıran ve yeni bir Behaviour ekleyen.
	class Replacer : public Behaviour {
	public:
		void onUpdate(Timestep) override {
			Entity entity = getEntity();
			entity.addComponent<Recorder>().label = "New";
			entity.removeComponent<Replacer>();
		}
		void onDestroy() override { events().push_back("replacer.destroy"); }
	};
}

TEST_SUITE("Behaviour") {
	TEST_CASE("yaşam döngüsü: create -> start -> update ... -> destroy") {
		events().clear();
		Scene scene;
		const Entity entity = scene.createEntity("E");
		Recorder& recorder = entity.addComponent<Recorder>();
		CHECK(events().empty());	// düzenleme sırasında hiçbir şey çağrılmaz
		SceneHost::updateEditor(scene, 0.016f);
		CHECK(events().empty());

		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(events() == std::vector<std::string>{ "R.create", "R.start", "R.update" });
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(recorder.updates == 2);
		CHECK(SceneHost::isRunning(scene));

		SceneHost::stopRuntime(scene);
		CHECK(events().back() == "R.destroy");
		CHECK_FALSE(SceneHost::isRunning(scene));
	}

	TEST_CASE("bütün onStart'lar onUpdate'lerden önce; çalışırken eklenen hemen oluşturulur") {
		events().clear();
		Scene scene;
		scene.createEntity("A").addComponent<Recorder>().label = "A";
		scene.createEntity("B").addComponent<Recorder>().label = "B";
		SceneHost::startRuntime(scene);
		events().clear();
		SceneHost::updateRuntime(scene, 0.016f);
		REQUIRE(events().size() == 4);
		CHECK(events()[0].ends_with(".start"));
		CHECK(events()[1].ends_with(".start"));
		CHECK(events()[2].ends_with(".update"));

		events().clear();
		Recorder& late = scene.createEntity("C").addComponent<Recorder>();
		CHECK(events() == std::vector<std::string>{ "R.create" });	// Awake hemen
		late.label = "C";
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(late.updates == 1);
	}

	TEST_CASE("devre dışı Behaviour ve pasif entity güncellenmez") {
		Scene scene;
		const Entity parent = scene.createEntity("P");
		const Entity child = scene.createEntity("C", parent);
		Recorder& disabled = scene.createEntity("D").addComponent<Recorder>();
		Recorder& childRecorder = child.addComponent<Recorder>();
		disabled.setEnabled(false);
		parent.setActive(false);
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(disabled.updates == 0);
		CHECK(childRecorder.updates == 0);
		parent.setActive(true);
		disabled.setEnabled(true);
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(disabled.updates == 1);
		CHECK(childRecorder.updates == 1);
	}

	TEST_CASE("Behaviour bileşenlere erişir; getComponent türeyen tipleri de bulur") {
		Scene scene;
		const Entity entity = scene.createEntity("E");
		entity.addComponent<Mover>().speed = 10.0f;
		SceneHost::updateRuntime(scene, 0.5f);
		CHECK(entity.getTransform().position.x == doctest::Approx(5.0f));

		entity.addComponent<Boss>().health = 99;
		CHECK(entity.getComponent<Enemy>()->health == 99);
		CHECK(entity.hasComponent<Boss>());
		CHECK(entity.getComponent<Recorder>() == nullptr);
		CHECK(scene.findEntitiesWith<Enemy>() == std::vector<Entity>{ entity });
		entity.removeComponent<Enemy>();
		CHECK_FALSE(entity.hasComponent<Boss>());
		CHECK(entity.hasComponent<Mover>());
	}

	TEST_CASE("güncelleme sırasında silme frame sonuna ertelenir") {
		events().clear();
		Scene scene;
		const Entity victim = scene.createEntity("Kurban");
		const Entity bomber = scene.createEntity("Bomba");
		bomber.addComponent<SelfDestruct>().other = victim;
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(events() == std::vector<std::string>{ "still-valid", "self-destruct.destroy" });
		CHECK_FALSE(victim.isValid());
		CHECK_FALSE(bomber.isValid());
		CHECK(scene.getEntityCount() == 0);
	}

	TEST_CASE("güncelleme sırasında kendini kaldırmak ve Behaviour eklemek güvenli") {
		events().clear();
		Scene scene;
		const Entity entity = scene.createEntity("E");
		entity.addComponent<Replacer>();
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK_FALSE(entity.hasComponent<Replacer>());
		REQUIRE(entity.hasComponent<Recorder>());
		CHECK(events() == std::vector<std::string>{ "R.create", "replacer.destroy" });
		SceneHost::updateRuntime(scene, 0.016f);
		CHECK(entity.getComponent<Recorder>()->updates == 1);
	}

	TEST_CASE("sahne silinirken çalışan Behaviour'ların onDestroy'u çağrılır") {
		events().clear();
		{
			Scene scene;
			scene.createEntity("E").addComponent<Recorder>();
			SceneHost::updateRuntime(scene, 0.016f);
		}
		CHECK(events().back() == "R.destroy");
	}

	TEST_CASE("Behaviour tipleri kayıt defterinde, isimleriyle") {
		Scene scene;
		scene.createEntity("E").addComponent<Mover>();
		const Detail::BehaviourType& type = Detail::behaviourTypeOf<Mover>();
		CHECK(type.name.ends_with("::Mover"));	// anonim namespace'te: "`anonymous namespace'::Mover"
		CHECK(ComponentRegistry::findBehaviourType(type.name) == &type);
		const auto types = ComponentRegistry::getBehaviourTypes();
		CHECK(std::find(types.begin(), types.end(), &type) != types.end());
		CHECK(Detail::makeBehaviourTypeName("class Oyun::Kapi") == "Oyun::Kapi");
		CHECK(Detail::makeBehaviourTypeName("struct Sablon<class A,struct B>") == "Sablon<A,B>");
		CHECK(&Detail::behaviourTypeOf<Mover>() == &Detail::behaviourTypeOf<Mover>());
	}
}
