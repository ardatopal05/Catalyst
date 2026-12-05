#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"
#include "Serialization/Yaml.h"

#include <filesystem>

using namespace Catalyst;

// Sahne dosyası (roadmap 6 bitti kriteri): kaydedilen sahne açıldığında birebir aynı.

// Adlı namespace: script tipleri dosyaya adlarıyla yazılır (anonim namespace'in adı YAML'da tırnak ister).
namespace SerializerTestTypes {
	enum class Team : int32_t { Red, Blue };

	class Guard : public Behaviour {
	public:
		float speed = 2.0f;
		Team team = Team::Red;
		Entity target;
		std::vector<Entity> patrol;
		Material uniform;
		std::vector<std::string> lines;
		bool alert = false;
	};

	// Şema sürümü 2: "speed" alanının adı "metersPerSecond" oldu.
	class Courier : public Behaviour {
	public:
		float metersPerSecond = 1.0f;
	};

	void registerTypes() {
		Reflection::reflectEnum<Team>({ { "Red", Team::Red }, { "Blue", Team::Blue } });
		Reflection::reflectBehaviour<Guard>()
			.field("speed", &Guard::speed)
			.field("team", &Guard::team)
			.field("target", &Guard::target)
			.field("patrol", &Guard::patrol)
			.field("uniform", &Guard::uniform)
			.field("lines", &Guard::lines)
			.field("alert", &Guard::alert);
		Reflection::reflectBehaviour<Courier>(2).field("metersPerSecond", &Courier::metersPerSecond);
	}

	// Bütün bileşen tipleri, hiyerarşi, script'ler ve referanslarıyla bir sahne.
	void buildScene(Scene& scene) {
		scene.getEnvironment().ambientColor = Color(0.1f, 0.2f, 0.3f);
		scene.getEnvironment().ambientIntensity = 0.75f;
		scene.getEnvironment().exposureMode = ExposureMode::Fixed;
		scene.getEnvironment().exposure = -1.5f;
		scene.getEnvironment().darkAdaptationSpeed = 0.25f;
		scene.getEnvironment().toneMapping = ToneMapping::ACES;
		scene.getEnvironment().sky = SkyMode::Texture;
		scene.getEnvironment().skyRotation = -45.0f;
		scene.getEnvironment().skyIntensity = 1.75f;
		scene.getEnvironment().atmosphereHaze = 2.5f;
		scene.getEnvironment().sunSize = 0.6f;

		const Entity camera = scene.createEntity("Kamera");
		Camera& settings = camera.addComponent<Camera>();
		settings.projection = ProjectionType::Orthographic;
		settings.orthographicSize = 7.5f;
		settings.primary = true;
		settings.backgroundColor = Color::fromHex(0x223344);
		camera.getTransform().position = { 1.0f, 2.0f, 3.0f };
		camera.getTransform().rotation = Quaternion::euler(10.0f, 20.0f, 30.0f);

		const Entity lamp = scene.createEntity("Lamba");
		lamp.setTag("Işık");
		Light& light = lamp.addComponent<Light>();
		light.type = LightType::Spot;
		light.color = Color(0.25f, 0.5f, 1.0f, 1.0f);
		light.spotAngle = 42.5f;

		const Entity platform = scene.createEntity("Platform");
		const Entity box = scene.createPrimitive(PrimitiveType::Cube, platform);
		box.getTransform().scale = { 1.0f, 0.5f, 2.0f };
		box.getComponent<MeshRenderer>()->materials.push_back(Material(UUID(0x1234567890ABCDEFull)));
		const Entity hidden = scene.createEntity("Gizli", box);
		hidden.setActive(false);

		Guard& guard = platform.addComponent<Guard>();
		guard.speed = 4.5f;
		guard.team = Team::Blue;
		guard.target = lamp;
		guard.patrol = { box, camera };
		guard.uniform = Material(UUID(0x0FEDCBA987654321ull));
		guard.lines = { "dur!", "kim var orada?" };
		guard.setEnabled(false);
	}
}

using namespace SerializerTestTypes;

TEST_SUITE("SceneSerializer") {
	TEST_CASE("round-trip: kaydedilen sahne birebir aynı yüklenir") {
		registerTypes();
		Scene original("Kale");
		buildScene(original);
		const std::string text = SceneSerializer::serialize(original);

		Scene loaded("bos");
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(loaded, text, &error), error);
		// Aynı sahne aynı metni üretir (alan sırası, kimlikler, sayılar dahil).
		CHECK(SceneSerializer::serialize(loaded) == text);

		CHECK(loaded.getName() == "Kale");
		CHECK(loaded.getEnvironment().ambientIntensity == 0.75f);
		CHECK(loaded.getEnvironment().exposureMode == ExposureMode::Fixed);
		CHECK(loaded.getEnvironment().exposure == -1.5f);
		CHECK(loaded.getEnvironment().darkAdaptationSpeed == 0.25f);
		CHECK(loaded.getEnvironment().toneMapping == ToneMapping::ACES);
		CHECK(loaded.getEnvironment().sky == SkyMode::Texture);
		CHECK(loaded.getEnvironment().skyRotation == -45.0f);
		CHECK(loaded.getEnvironment().skyIntensity == 1.75f);
		CHECK(loaded.getEnvironment().atmosphereHaze == 2.5f);
		CHECK(loaded.getEnvironment().sunSize == 0.6f);
		CHECK(loaded.getEntityCount() == original.getEntityCount());
		const std::vector<Entity> roots = loaded.getRootEntities();
		REQUIRE(roots.size() == 3);
		CHECK(roots[0].getName() == "Kamera");
		CHECK(roots[0].getID() == original.findByName("Kamera").getID());
		CHECK(roots[0].getComponent<Camera>()->projection == ProjectionType::Orthographic);
		CHECK(roots[0].getComponent<Camera>()->backgroundColor == Color::fromHex(0x223344));
		CHECK(roots[0].getTransform().rotation == original.findByName("Kamera").getTransform().rotation);
		CHECK(roots[1].getTag() == "Işık");
		CHECK(roots[1].getComponent<Light>()->type == LightType::Spot);
		CHECK(roots[1].getComponent<Light>()->spotAngle == 42.5f);

		const Entity platform = roots[2];
		const Entity box = platform.getChild(0);
		REQUIRE(box.isValid());
		CHECK(box.getTransform().scale == Vector3(1.0f, 0.5f, 2.0f));
		const MeshRenderer* renderer = box.getComponent<MeshRenderer>();
		REQUIRE(renderer != nullptr);
		CHECK(renderer->mesh == Mesh::primitive(PrimitiveType::Cube));
		REQUIRE(renderer->materials.size() == 2);
		CHECK(renderer->materials[1].getID() == UUID(0x1234567890ABCDEFull));
		CHECK_FALSE(box.getChild(0).isActive());

		const Guard* guard = platform.getComponent<Guard>();
		REQUIRE(guard != nullptr);
		CHECK(guard->speed == 4.5f);
		CHECK(guard->team == Team::Blue);
		CHECK_FALSE(guard->isEnabled());
		// Entity referansları yeni sahnedeki entity'lere çözülür.
		CHECK(guard->target == roots[1]);
		REQUIRE(guard->patrol.size() == 2);
		CHECK(guard->patrol[0] == box);
		CHECK(guard->patrol[1] == roots[0]);
		CHECK(guard->uniform.getID() == UUID(0x0FEDCBA987654321ull));
		CHECK(guard->lines == std::vector<std::string>{ "dur!", "kim var orada?" });
	}

	TEST_CASE("dosyaya kaydet ve aç") {
		registerTypes();
		Scene original("Dosya");
		buildScene(original);
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "catalyst-scene-test" / "Test.cscene";
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::save(original, path, &error), error);
		const std::unique_ptr<Scene> loaded = SceneSerializer::load(path, &error);
		REQUIRE_MESSAGE(loaded, error);
		CHECK(SceneSerializer::serialize(*loaded) == SceneSerializer::serialize(original));
		std::error_code ec;
		std::filesystem::remove_all(path.parent_path(), ec);
	}

	TEST_CASE("bilinmeyen bileşen ve script'ler atılmaz, geri yazılır") {
		const char* text = R"(formatVersion: 1
name: "Eski"
entities:
  - id: "00000000000000AA"
    name: "Kutu"
    components:
      Transform: { position: [1, 2, 3], rotation: [0, 0, 0, 1], scale: [1, 1, 1] }
      Gelecekteki: { deger: 5 }
    behaviours:
      - type: SilinmisScript
        enabled: true
        fields: { hiz: 12 }
)";
		Scene scene;
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(scene, text, &error), error);
		const Entity box = scene.findByName("Kutu");
		REQUIRE(box.isValid());
		CHECK(box.getTransform().position == Vector3(1.0f, 2.0f, 3.0f));
		const std::string saved = SceneSerializer::serialize(scene);
		CHECK(saved.find("Gelecekteki") != std::string::npos);
		CHECK(saved.find("SilinmisScript") != std::string::npos);
		CHECK(saved.find("hiz: 12") != std::string::npos);
	}

	TEST_CASE("bağlanamayan script tipleri adlarıyla listelenir; oyun kodu beklenirken de veri korunur") {
		const char* text = R"(formatVersion: 1
entities:
  - id: "00000000000000AB"
    name: "Bir"
    components:
      Transform: { position: [0, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1] }
    behaviours:
      - { type: Kapi, enabled: true, fields: { hiz: 2 } }
      - { type: Anahtar, enabled: true, fields: {} }
  - id: "00000000000000AC"
    name: "Iki"
    components:
      Transform: { position: [0, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1] }
    behaviours:
      - { type: Kapi, enabled: true, fields: { hiz: 3 } }
)";
		SceneSerializer::setScriptsPending(true);	// editörün ilk derlemesi sürerken açılan sahne
		Scene scene;
		std::string error;
		const bool loaded = SceneSerializer::deserialize(scene, text, &error);
		SceneSerializer::setScriptsPending(false);
		REQUIRE_MESSAGE(loaded, error);
		CHECK(SceneSerializer::getUnresolvedBehaviourTypes(scene) == std::vector<std::string>{ "Kapi", "Anahtar" });
		const std::string saved = SceneSerializer::serialize(scene);
		CHECK(saved.find("hiz: 3") != std::string::npos);
		CHECK(SceneSerializer::resolveBehaviours(scene) == 0);	// tipler hâlâ yok
		CHECK(SceneSerializer::getUnresolvedBehaviourTypes(scene).size() == 2);
	}

	TEST_CASE("dosyadaki geçersiz sayılar okunurken sınırlarına çekilir (negatif ışık menzili)") {
		const char* text = R"(formatVersion: 1
entities:
  - id: "00000000000000CC"
    name: "Fener"
    components:
      Light: { type: Spot, color: [1, 1, 1, 1], intensity: -3, range: -5, spotAngle: 400 }
  - id: "00000000000000CD"
    name: "Kamera"
    components:
      Camera: { projection: Orthographic, orthographicSize: -2, nearClip: -1, farClip: 0 }
)";
		Scene scene;
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(scene, text, &error), error);
		const Light* light = scene.findByName("Fener").getComponent<Light>();
		REQUIRE(light != nullptr);
		CHECK(light->intensity == 0.0f);
		CHECK(light->range == 0.0f);
		CHECK(light->spotAngle == 179.0f);
		const Camera* camera = scene.findByName("Kamera").getComponent<Camera>();
		REQUIRE(camera != nullptr);
		CHECK(camera->orthographicSize == 0.01f);
		CHECK(camera->nearClip == 0.01f);
		CHECK(camera->farClip == 0.02f);
	}

	TEST_CASE("eski şema sürümü yükseltilir") {
		registerTypes();
		SceneSerializer::registerMigration(Catalyst::Detail::behaviourTypeOf<Courier>().name, [](YAML::Node& data, uint32_t fromVersion) {
			if (fromVersion == 1 && data["speed"]) {
				data["metersPerSecond"] = data["speed"];
				data.remove("speed");
			}
		});
		const std::string text = std::format(R"(formatVersion: 1
entities:
  - id: "00000000000000BB"
    name: "Kurye"
    behaviours:
      - type: {}
        fields: {{ speed: 7.25 }}
)", Catalyst::Detail::behaviourTypeOf<Courier>().name);
		Scene scene;
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(scene, text, &error), error);
		const Courier* courier = scene.findByName("Kurye").getComponent<Courier>();
		REQUIRE(courier != nullptr);
		CHECK(courier->metersPerSecond == 7.25f);
		// Yeni dosyalar güncel sürümle yazılır.
		CHECK(SceneSerializer::serialize(scene).find("_version: 2") != std::string::npos);
	}

	TEST_CASE("pozlama ve ton eşleme alanları olmayan eski sahne varsayılanlarla açılır") {
		const std::string text = R"(formatVersion: 1
environment:
  ambientColor: [0.42, 0.46, 0.52, 1]
  ambientIntensity: 0.5
entities: []
)";
		Scene scene;
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(scene, text, &error), error);
		const Environment& environment = scene.getEnvironment();
		CHECK(environment.ambientIntensity == 0.5f);
		CHECK(environment.exposureMode == ExposureMode::Automatic);
		CHECK(environment.exposure == 0.0f);
		CHECK(environment.toneMapping == ToneMapping::AgX);
		// Gökyüzünden önceki sahneler tek renkli arka planla açılır (görünüşleri değişmez).
		CHECK(environment.sky == SkyMode::Color);
	}

	TEST_CASE("gölge ayarları kaydedilir; eski sahnelerde gölgeler açık") {
		Scene scene;
		Entity lamp = scene.createEntity("Lamba");
		Light& light = lamp.addComponent<Light>();
		light.type = LightType::Spot;
		light.shadows = false;
		light.shadowResolution = ShadowResolution::High;
		light.shadowStrength = 0.6f;
		light.shadowDistance = 45.0f;
		light.shadowBias = 2.0f;
		light.shadowNormalBias = 0.5f;
		Entity box = scene.createEntity("Kutu");
		box.addComponent<MeshRenderer>().castShadows = false;

		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, SceneSerializer::serialize(scene)));
		const Light& result = *loaded.findByName("Lamba").getComponent<Light>();
		CHECK_FALSE(result.shadows);
		CHECK(result.shadowResolution == ShadowResolution::High);
		CHECK(result.shadowStrength == 0.6f);
		CHECK(result.shadowDistance == 45.0f);
		CHECK(result.shadowBias == 2.0f);
		CHECK(result.shadowNormalBias == 0.5f);
		CHECK_FALSE(loaded.findByName("Kutu").getComponent<MeshRenderer>()->castShadows);

		const std::string old = R"(formatVersion: 1
entities:
  - id: "00000000000000A1"
    name: "Güneş"
    tag: ""
    active: true
    components:
      Light:
        type: Directional
        intensity: 2
  - id: "00000000000000A2"
    name: "Kutu"
    tag: ""
    active: true
    components:
      MeshRenderer:
        enabled: true
)";
		Scene oldScene;
		std::string error;
		REQUIRE_MESSAGE(SceneSerializer::deserialize(oldScene, old, &error), error);
		const Light& sun = *oldScene.findByName("Güneş").getComponent<Light>();
		CHECK(sun.shadows);
		CHECK(sun.shadowResolution == ShadowResolution::Medium);
		CHECK(sun.shadowDistance == 80.0f);
		CHECK(oldScene.findByName("Kutu").getComponent<MeshRenderer>()->castShadows);
	}

	TEST_CASE("yeni sahnelerin gökyüzü atmosfer") {
		Scene scene;
		CHECK(scene.getEnvironment().sky == SkyMode::Atmosphere);
		Scene loaded;
		REQUIRE(SceneSerializer::deserialize(loaded, SceneSerializer::serialize(scene)));
		CHECK(loaded.getEnvironment().sky == SkyMode::Atmosphere);
	}

	TEST_CASE("bozuk ya da daha yeni dosya reddedilir") {
		Scene scene;
		std::string error;
		CHECK_FALSE(SceneSerializer::deserialize(scene, "entities: [ {", &error));
		CHECK_FALSE(error.empty());
		CHECK_FALSE(SceneSerializer::deserialize(scene, "formatVersion: 99\n", &error));
	}

	TEST_CASE("entity alt ağacı kopyalanır: yeni kimlikler, iç referanslar kopyalara bağlanır") {
		registerTypes();
		Scene scene("Kale");
		buildScene(scene);
		const Entity platform = scene.findByName("Platform");
		const Entity box = platform.getChild(0);
		const Entity lamp = scene.findByName("Lamba");
		const size_t before = scene.getEntityCount();

		const std::string text = SceneSerializer::serializeEntities(scene, std::vector<Entity>{ platform });
		SceneSerializer::EntityReadOptions options;
		options.overrideParent = true;
		options.parent = lamp;
		std::string error;
		const std::vector<Entity> roots = SceneSerializer::deserializeEntities(scene, text, options, &error);
		INFO(error);
		REQUIRE(roots.size() == 1);
		const Entity copy = roots[0];
		CHECK(scene.getEntityCount() == before + 3);	// Platform + Kutu + Gizli
		CHECK(copy.getID() != platform.getID());
		CHECK(copy.getName() == "Platform");
		CHECK(copy.getParent() == lamp);
		const Entity copiedBox = copy.getChild(0);
		REQUIRE(copiedBox.isValid());
		CHECK(copiedBox != box);
		CHECK(copiedBox.getTransform().scale == Vector3(1.0f, 0.5f, 2.0f));
		CHECK_FALSE(copiedBox.getChild(0).isActive());

		const Guard* guard = copy.getComponent<Guard>();
		REQUIRE(guard != nullptr);
		CHECK(guard->patrol[0] == copiedBox);			// kopyalananlar arasındaki referans: kopyaya
		CHECK(guard->patrol[1] == scene.findByName("Kamera"));	// dışarıdaki referans: aynı kalır
		CHECK(guard->target == lamp);
	}

	TEST_CASE("silinen alt ağaç aynı kimliklerle ve eski yerine geri yüklenir") {
		registerTypes();
		Scene scene("Kale");
		buildScene(scene);
		const Entity platform = scene.findByName("Platform");
		const UUID platformID = platform.getID(), boxID = platform.getChild(0).getID();
		const size_t index = SceneHost::getSiblingIndex(platform);
		const std::string original = SceneSerializer::serialize(scene);

		const std::string text = SceneSerializer::serializeEntities(scene, std::vector<Entity>{ platform });
		scene.destroy(platform);
		CHECK_FALSE(scene.findByID(platformID).isValid());

		SceneSerializer::EntityReadOptions options;
		options.newIds = false;
		const std::vector<Entity> roots = SceneSerializer::deserializeEntities(scene, text, options);
		REQUIRE(roots.size() == 1);
		SceneHost::setSiblingIndex(roots[0], index);
		CHECK(roots[0].getID() == platformID);
		CHECK(scene.findByID(boxID).getParent() == roots[0]);
		CHECK(SceneSerializer::serialize(scene) == original);	// sahne silmeden önceki haliyle bayt bayt aynı
	}
}
