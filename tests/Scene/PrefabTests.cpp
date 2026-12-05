#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Asset/EditorAssetManager.h"
#include "Core/FileSystem/PathText.h"
#include "Scene/Prefab.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

using namespace Catalyst;

// Prefab'lar: asset, örnekler, override'lar, Apply / Revert, değişikliklerin yayılması, iç içe prefab'lar.

namespace PrefabTestTypes {
	class Turret : public Behaviour {
	public:
		float range = 10.0f;
		Entity barrel;
		Prefab ammo;
		int created = 0;			// kaydedilmez
		float rangeAtCreate = -1.0f;	// kaydedilmez
		void onCreate() override {
			++created;
			rangeAtCreate = range;
		}
	};

	void registerTypes() {
		Reflection::reflectBehaviour<Turret>()
			.field("range", &Turret::range)
			.field("barrel", &Turret::barrel)
			.field("ammo", &Turret::ammo);
	}
}

using namespace PrefabTestTypes;

namespace {
	// Geçici bir proje (prefab dosyaları) ve onu açmış, geçerli asset yöneticisi.
	struct PrefabProject {
		std::filesystem::path root;
		EditorAssetManager assets{ nullptr, nullptr };
		AssetManager* previous = AssetManager::getCurrent();

		explicit PrefabProject(const char* name) {
			registerTypes();
			root = std::filesystem::temp_directory_path() / "catalyst-prefab-tests" / name;
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
			std::filesystem::create_directories(root);
			assets.openProject(root, {});
			AssetManager::setCurrent(&assets);
		}
		~PrefabProject() {
			AssetManager::setCurrent(previous);
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
		}

		// Dosyayı yazar ve yöneticiye bildirir (editör kaydedince de böyle); asset'in kimliği.
		UUID write(const std::string& relative, const std::string& text) {
			const std::filesystem::path path = root / PathText::fromUtf8(relative);
			std::filesystem::create_directories(path.parent_path());
			const bool existed = std::filesystem::exists(path);
			std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
			const FileChange change{ existed ? FileChange::Action::Modified : FileChange::Action::Added, path, {} };
			assets.onFilesChanged(std::span(&change, 1));
			return assets.findByPath(relative);
		}
	};

	// Kule (Turret: range 25, barrel -> Namlu) / Namlu (Light 3) / Taban (BoxCollider)
	Entity buildTurret(Scene& scene) {
		const Entity tower = scene.createEntity("Kule");
		tower.getTransform().position = Vector3(1.0f, 0.0f, 0.0f);
		const Entity barrel = scene.createEntity("Namlu", tower);
		barrel.getTransform().position = Vector3(0.0f, 2.0f, 0.0f);
		barrel.addComponent<Light>().intensity = 3.0f;
		const Entity base = scene.createEntity("Taban", tower);
		base.addComponent<BoxCollider>();
		Turret& turret = tower.addComponent<Turret>();
		turret.range = 25.0f;
		turret.barrel = barrel;
		return tower;
	}

	// Sahnedeki varlıktan prefab dosyası ve varlığı ona bağlar (editörde "Prefab oluştur").
	UUID makePrefab(PrefabProject& project, Entity root, const std::string& path) {
		const UUID id = project.write(path, PrefabUtility::createPrefabText(root));
		PrefabUtility::link(root, id, project.assets);
		return id;
	}

	bool contains(const std::vector<std::string>& list, const std::string& value) {
		return std::find(list.begin(), list.end(), value) != list.end();
	}

	Turret* turretOf(Entity entity) {
		return entity ? entity.getComponent<Turret>() : nullptr;
	}
}

TEST_SUITE("Prefab") {
	TEST_CASE("türetilen kimlikler ters çevrilir ve örnekler arasında çakışmaz") {
		for (int i = 0; i < 200; ++i) {
			const UUID instance, local;
			const UUID derived = PrefabUtility::deriveId(instance, local);
			CHECK(derived.isValid());
			CHECK(derived != local);
			CHECK(PrefabUtility::localId(instance, derived) == local);
			CHECK(PrefabUtility::deriveId(UUID(), local) != derived);
		}
	}

	TEST_CASE("varlıktan prefab: kimlikler değişmez, sahne dosyasına yalnızca örnek ve override'lar yazılır, geri yüklenir") {
		PrefabProject project("create");
		Scene scene;
		const Entity tower = buildTurret(scene);
		const UUID barrelId = tower.findChild("Namlu").getID();
		const UUID prefab = makePrefab(project, tower, "prefabs/Kule.cprefab");
		REQUIRE(prefab.isValid());
		CHECK(Prefab(prefab).isValid());
		CHECK(Prefab(prefab).getName().starts_with("Kule"));
		CHECK(PrefabUtility::isInstanceRoot(tower));
		CHECK(PrefabUtility::isPartOfInstance(tower.findChild("Namlu")));
		CHECK(tower.findChild("Namlu").getID() == barrelId);	// referanslar kopmaz
		CHECK(PrefabUtility::getOverriddenProperties(tower).empty());

		const std::string text = SceneSerializer::serialize(scene);
		CHECK(text.find("prefab:") != std::string::npos);
		CHECK(text.find("Namlu") == std::string::npos);		// çocuklar prefab'dan gelir
		CHECK(text.find("Light:") == std::string::npos);	// bileşen (Environment'ın "fogLightShafts" alanı değil)

		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, text));
		const Entity copy = loaded.findByID(tower.getID());
		REQUIRE(copy.isValid());
		CHECK(PrefabUtility::isInstanceRoot(copy));
		CHECK(copy.getTransform().position == Vector3(1.0f, 0.0f, 0.0f));
		const Entity barrel = copy.findChild("Namlu");
		REQUIRE(barrel.isValid());
		CHECK(barrel.getID() == barrelId);
		CHECK(barrel.getComponent<Light>()->intensity == 3.0f);
		REQUIRE(turretOf(copy) != nullptr);
		CHECK(turretOf(copy)->range == 25.0f);
		CHECK(turretOf(copy)->barrel == barrel);
		CHECK(copy.findChild("Taban").hasComponent<BoxCollider>());
		CHECK(SceneSerializer::serialize(loaded) == text);	// kararlı
	}

	TEST_CASE("örnekler: kendi kimlikleri, referansları kendi içinde; override'lar saklanır ve geri yüklenir") {
		PrefabProject project("overrides");
		Scene source;
		const UUID prefab = makePrefab(project, buildTurret(source), "Kule.cprefab");

		Scene scene;
		const Entity a = PrefabUtility::instantiate(scene, prefab);
		const Entity b = PrefabUtility::instantiate(scene, prefab);
		REQUIRE(a.isValid());
		REQUIRE(b.isValid());
		CHECK(a.findChild("Namlu").getID() != b.findChild("Namlu").getID());
		CHECK(turretOf(a)->barrel == a.findChild("Namlu"));
		CHECK(turretOf(b)->barrel == b.findChild("Namlu"));

		// b'yi değiştir: ad, alan, script alanı, eklenen ve silinen bileşen, silinen çocuk
		b.setName("Büyük Kule");
		b.findChild("Namlu").getComponent<Light>()->intensity = 5.0f;
		turretOf(b)->range = 40.0f;
		b.addComponent<RigidBody>();
		b.findChild("Taban").removeComponent<BoxCollider>();
		CHECK(contains(PrefabUtility::getOverriddenProperties(b), "name"));
		CHECK(contains(PrefabUtility::getOverriddenProperties(b), "+RigidBody"));
		CHECK(contains(PrefabUtility::getOverriddenProperties(b), "PrefabTestTypes::Turret#0.range"));
		CHECK(contains(PrefabUtility::getOverriddenProperties(b.findChild("Namlu")), "Light.intensity"));
		CHECK(contains(PrefabUtility::getOverriddenProperties(b.findChild("Taban")), "-BoxCollider"));
		CHECK(PrefabUtility::getOverriddenProperties(a).empty());

		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, SceneSerializer::serialize(scene)));
		const Entity la = loaded.findByID(a.getID());
		const Entity lb = loaded.findByID(b.getID());
		REQUIRE(la.isValid());
		REQUIRE(lb.isValid());
		CHECK(lb.getName() == "Büyük Kule");
		CHECK(lb.findChild("Namlu").getComponent<Light>()->intensity == 5.0f);
		CHECK(turretOf(lb)->range == 40.0f);
		CHECK(lb.hasComponent<RigidBody>());
		CHECK_FALSE(lb.findChild("Taban").hasComponent<BoxCollider>());
		CHECK(la.getName() == "Kule");
		CHECK(turretOf(la)->range == 25.0f);
		CHECK(la.findChild("Taban").hasComponent<BoxCollider>());
	}

	TEST_CASE("prefab değişince örnekler güncellenir, override'lar korunur; Apply ve Revert") {
		PrefabProject project("propagate");
		Scene source;
		const UUID prefab = makePrefab(project, buildTurret(source), "Kule.cprefab");
		Scene scene;
		const Entity a = PrefabUtility::instantiate(scene, prefab);
		const Entity b = PrefabUtility::instantiate(scene, prefab);
		b.getTransform().position = Vector3(10.0f, 0.0f, 0.0f);
		b.findChild("Namlu").getComponent<Light>()->intensity = 5.0f;	// override

		// a'da değiştirip Apply: prefab'ın yeni hali
		a.findChild("Namlu").getComponent<Light>()->intensity = 7.0f;
		turretOf(a)->range = 30.0f;
		a.getTransform().position = Vector3(-4.0f, 0.0f, 0.0f);		// kökün yeri prefab'a gitmez
		project.write("Kule.cprefab", PrefabUtility::createApplyText(a));
		CHECK(PrefabUtility::propagate(scene, project.assets) == 2);

		CHECK(turretOf(a)->range == 30.0f);
		CHECK(PrefabUtility::getOverriddenProperties(a).empty());
		CHECK(PrefabUtility::getOverriddenProperties(a.findChild("Namlu")).empty());
		CHECK(a.getTransform().position == Vector3(-4.0f, 0.0f, 0.0f));
		CHECK(turretOf(b)->range == 30.0f);								// yayıldı
		CHECK(b.findChild("Namlu").getComponent<Light>()->intensity == 5.0f);	// override korundu
		CHECK(b.getTransform().position == Vector3(10.0f, 0.0f, 0.0f));
		CHECK(project.assets.getPrefab(prefab)->entities[0]["components"]["Transform"]["position"].as<std::vector<float>>() ==
			std::vector<float>{ 1.0f, 0.0f, 0.0f });

		// Revert: override'lar gider, kökün yeri kalır
		b.setName("Değişik");
		b.addComponent<RigidBody>();
		PrefabUtility::revert(b, project.assets);
		CHECK(b.getName() == "Kule");
		CHECK_FALSE(b.hasComponent<RigidBody>());
		CHECK(b.findChild("Namlu").getComponent<Light>()->intensity == 7.0f);
		CHECK(b.getTransform().position == Vector3(10.0f, 0.0f, 0.0f));
		CHECK(PrefabUtility::getOverriddenProperties(b.findChild("Namlu")).empty());
	}

	TEST_CASE("prefab'dan çıkan alt nesne silinir; ona eklenmiş nesne kaybolmaz; örneğe eklenen nesne ayrıca kaydedilir") {
		PrefabProject project("structure");
		Scene source;
		const UUID prefab = makePrefab(project, buildTurret(source), "Kule.cprefab");
		Scene scene;
		const Entity a = PrefabUtility::instantiate(scene, prefab);
		const Entity b = PrefabUtility::instantiate(scene, prefab);
		const Entity flag = scene.createEntity("Bayrak", b.findChild("Namlu"));	// örneğe eklendi
		CHECK_FALSE(PrefabUtility::isPartOfInstance(flag));

		// Sahneye kaydedilip açılınca eklenen nesne de gelir
		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, SceneSerializer::serialize(scene)));
		REQUIRE(loaded.findByID(flag.getID()).isValid());
		CHECK(loaded.findByID(flag.getID()).getParent().getName() == "Namlu");

		// Prefab'dan Namlu çıkarılır (a'da silip Apply)
		scene.destroy(a.findChild("Namlu"));
		CHECK(PrefabUtility::getOverrides(a)["removedEntities"].size() == 1);
		project.write("Kule.cprefab", PrefabUtility::createApplyText(a));
		PrefabUtility::propagate(scene, project.assets);
		CHECK_FALSE(b.findChild("Namlu").isValid());
		REQUIRE(flag.isValid());
		CHECK(flag.getParent() == b);	// örneğin köküne taşındı
		CHECK_FALSE(turretOf(b)->barrel.isValid());
	}

	TEST_CASE("oyun çalışırken instantiate: alanlar okunduktan sonra onCreate, konum ve referanslar") {
		PrefabProject project("runtime");
		Scene source;
		const UUID prefab = makePrefab(project, buildTurret(source), "Kule.cprefab");
		Scene scene;
		SceneHost::updateRuntime(scene, 1.0f / 60.0f);	// oyun başladı
		const Entity spawned = scene.instantiate(Prefab(prefab), Vector3(0.0f, 0.0f, -5.0f));
		REQUIRE(spawned.isValid());
		Turret* turret = turretOf(spawned);
		REQUIRE(turret != nullptr);
		CHECK(turret->created == 1);
		CHECK(turret->rangeAtCreate == 25.0f);
		CHECK(turret->barrel == spawned.findChild("Namlu"));
		CHECK(spawned.getTransform().position == Vector3(0.0f, 0.0f, -5.0f));
		CHECK(spawned.findChild("Namlu").getTransform().getWorldPosition() == Vector3(0.0f, 2.0f, -5.0f));
		// Parent'lı: konum parent'a göre
		const Entity holder = scene.createEntity("Tutucu");
		holder.getTransform().position = Vector3(100.0f, 0.0f, 0.0f);
		const Entity child = scene.instantiate(Prefab(prefab), holder);
		REQUIRE(child.isValid());
		CHECK(child.getParent() == holder);
		CHECK(child.getTransform().getWorldPosition() == Vector3(101.0f, 0.0f, 0.0f));
		CHECK_FALSE(scene.instantiate(Prefab(UUID(0x1234ull))).isValid());	// bulunamadı
		SceneHost::updateRuntime(scene, 1.0f / 60.0f);
		CHECK(turret->created == 1);
	}

	TEST_CASE("kopyala-yapıştır: yeni kimlikli yeni örnek (override'larıyla), çocuğun kopyası sıradan nesne") {
		PrefabProject project("paste");
		Scene source;
		const UUID prefab = makePrefab(project, buildTurret(source), "Kule.cprefab");
		Scene scene;
		const Entity a = PrefabUtility::instantiate(scene, prefab);
		turretOf(a)->range = 40.0f;
		const Entity extra = scene.createEntity("Ek", a);
		const std::vector<Entity> roots{ a };
		const std::vector<Entity> pasted = SceneSerializer::deserializeEntities(scene, SceneSerializer::serializeEntities(scene, roots), {});
		REQUIRE(pasted.size() == 1);
		const Entity copy = pasted[0];
		CHECK(copy.getID() != a.getID());
		CHECK(PrefabUtility::isInstanceRoot(copy));
		CHECK(turretOf(copy)->range == 40.0f);
		CHECK(turretOf(copy)->barrel == copy.findChild("Namlu"));
		CHECK(copy.findChild("Namlu").getID() == PrefabUtility::deriveId(copy.getID(), PrefabUtility::localId(a.getID(), a.findChild("Namlu").getID())));
		REQUIRE(copy.findChild("Ek").isValid());
		CHECK(copy.findChild("Ek").getID() != extra.getID());

		const std::vector<Entity> inner{ a.findChild("Namlu") };
		const std::vector<Entity> pastedChild = SceneSerializer::deserializeEntities(scene, SceneSerializer::serializeEntities(scene, inner), {});
		REQUIRE(pastedChild.size() == 1);
		CHECK_FALSE(PrefabUtility::isPartOfInstance(pastedChild[0]));
		CHECK(pastedChild[0].getComponent<Light>()->intensity == 3.0f);
	}

	TEST_CASE("iç içe prefab: dış prefab iç prefab'ın içeriğini taşır, iç değişince dış ve örnekleri güncellenir") {
		PrefabProject project("nested");
		Scene source;
		const Entity eye = source.createEntity("Göz");
		eye.addComponent<Light>().intensity = 1.0f;
		const UUID inner = makePrefab(project, eye, "Göz.cprefab");
		// Dış prefab'ın dosyası: kök + iç prefab'ın bir örneği (override'lı)
		const UUID outerRoot, eyeInstance;
		const std::string outerText = std::format(
			"formatVersion: 1\nentities:\n"
			"  - id: \"{0}\"\n    name: \"Robot\"\n    tag: \"\"\n    active: true\n    components:\n      Transform: {{position: [0, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1]}}\n"
			"  - id: \"{1}\"\n    prefab: \"{2}\"\n    parent: \"{0}\"\n    overrides:\n      entities:\n        - source: \"{3}\"\n          components:\n            Light: {{intensity: 9}}\n",
			Yaml::formatUUID(outerRoot), Yaml::formatUUID(eyeInstance), Yaml::formatUUID(inner), Yaml::formatUUID(eye.getID()));
		const UUID outer = project.write("Robot.cprefab", outerText);
		REQUIRE(project.assets.getPrefab(outer) != nullptr);
		Scene scene;
		const Entity robot = PrefabUtility::instantiate(scene, outer);
		REQUIRE(robot.isValid());
		const Entity robotEye = robot.findChild("Göz");
		REQUIRE(robotEye.isValid());
		CHECK(robotEye.getComponent<Light>()->intensity == 9.0f);
		CHECK(PrefabUtility::getInstanceRoot(robotEye) == robot);

		// İç prefab değişti (adı): dış prefab yeniden yüklenir, örnek güncellenir (override korunur)
		eye.setName("Kırmızı Göz");
		project.write("Göz.cprefab", PrefabUtility::createApplyText(eye));
		CHECK(PrefabUtility::propagate(scene, project.assets) == 1);
		REQUIRE(robot.findChild("Kırmızı Göz").isValid());
		CHECK(robot.findChild("Kırmızı Göz").getComponent<Light>()->intensity == 9.0f);
	}

	TEST_CASE("bulunamayan prefab: yer tutucu, kaydı korunur; kendini içeren prefab çökmez") {
		PrefabProject project("missing");
		const UUID unknown(0xABCDEF0011223344ull), id;
		const std::string text = std::format("formatVersion: 1\nname: \"S\"\nentities:\n  - id: \"{}\"\n    prefab: \"{}\"\n    overrides:\n      entities: []\n",
			Yaml::formatUUID(id), Yaml::formatUUID(unknown));
		Scene scene;
		REQUIRE(SceneSerializer::deserialize(scene, text));
		const Entity placeholder = scene.findByID(id);
		REQUIRE(placeholder.isValid());
		CHECK(placeholder.getName().starts_with("Eksik prefab"));
		const std::string saved = SceneSerializer::serialize(scene);
		CHECK(saved.find(Yaml::formatUUID(unknown)) != std::string::npos);
		Scene again;
		REQUIRE(SceneSerializer::deserialize(again, saved));
		CHECK(again.findByID(id).isValid());

		// Kendini içeren prefab
		const std::string path = "Döngü.cprefab";
		const UUID loopRoot, loopChild;
		project.write(path, "formatVersion: 1\nentities:\n  - id: \"" + Yaml::formatUUID(loopRoot) + "\"\n    name: \"D\"\n");
		const UUID loop = project.assets.findByPath(path);
		project.write(path, std::format("formatVersion: 1\nentities:\n  - id: \"{0}\"\n    name: \"D\"\n  - id: \"{1}\"\n    prefab: \"{2}\"\n    parent: \"{0}\"\n",
			Yaml::formatUUID(loopRoot), Yaml::formatUUID(loopChild), Yaml::formatUUID(loop)));
		const std::shared_ptr<const PrefabData> data = project.assets.getPrefab(loop);
		REQUIRE(data != nullptr);
		CHECK(data->ids.size() == 2);	// iç örnek yer tutucu oldu
	}
}
