#include <doctest/doctest.h>
#include "Catalyst/Script.h"
#include "Animation/AnimationClipData.h"
#include "Animation/AnimationSystem.h"
#include "Asset/EditorAssetManager.h"
#include "Asset/ModelImporter.h"
#include "Core/FileSystem/PathText.h"
#include "Renderer/ModelLoader.h"
#include "Scene/Prefab.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"

#include <glm/gtc/epsilon.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Catalyst;

// Animasyon (roadmap 9.5): klip örnekleme, glTF skin/animasyon importu, model kurulumu, Animator, skin matrisleri.

namespace {
	constexpr float Frame = 1.0f / 60.0f;

	std::filesystem::path wormPath() {
		return std::filesystem::path(CATALYST_TEST_REPO_DIR) / "sandbox/assets/models/Worm/Worm.gltf";
	}

	glm::vec4 quatAxis(const glm::vec3& axis, float degrees) {
		const float half = glm::radians(degrees) * 0.5f;
		return glm::vec4(axis * std::sin(half), std::cos(half));
	}

	bool near(const Vector3& a, const Vector3& b, float epsilon = 1.0e-3f) {
		return std::abs(a.x - b.x) < epsilon && std::abs(a.y - b.y) < epsilon && std::abs(a.z - b.z) < epsilon;
	}

	// Dönüşler aynı mı (q ve -q aynı dönüştür).
	bool sameRotation(const Quaternion& a, const glm::vec4& b, float epsilon = 1.0e-3f) {
		const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
		return std::abs(std::abs(dot) - 1.0f) < epsilon;
	}

	// Worm.gltf'li geçici proje (asset yöneticisi kayıtlı).
	struct WormProject {
		std::filesystem::path root;
		EditorAssetManager assets{ nullptr, nullptr };
		AssetManager* previous = AssetManager::getCurrent();
		UUID model = UUID::invalid();

		explicit WormProject(const char* name) {
			root = std::filesystem::temp_directory_path() / "catalyst-animation-tests" / name;
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
			std::filesystem::create_directories(root / "Models");
			std::filesystem::copy_file(wormPath(), root / "Models" / "Worm.gltf");
			assets.openProject(root, {});
			AssetManager::setCurrent(&assets);
			model = assets.findByPath("Models/Worm.gltf");
			REQUIRE(model.isValid());
			REQUIRE(assets.getModel(model) == nullptr);	// yüklemeyi başlatır
			assets.waitForLoads();
			REQUIRE(assets.getModel(model) != nullptr);
		}
		~WormProject() {
			AssetManager::setCurrent(previous);
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
		}
	};

	void run(Scene& scene, float seconds) {
		for (float t = 0.0f; t < seconds - 1.0e-4f; t += Frame)
			SceneHost::updateRuntime(scene, Timestep(Frame));
	}

	Entity child(Entity parent, const char* name) {
		return parent ? parent.findChild(name) : Entity();
	}
}

TEST_SUITE("Animation") {
	TEST_CASE("klip örnekleme: step, linear (kısa yoldan slerp), cubic spline; ilk anahtardan önce ve sondan sonra uçlar") {
		AnimationChannel step;
		step.property = AnimationProperty::Position;
		step.interpolation = AnimationInterpolation::Step;
		step.times = { 0.0f, 1.0f, 2.0f };
		step.values = { glm::vec4(0.0f), glm::vec4(1.0f, 0.0f, 0.0f, 0.0f), glm::vec4(2.0f, 0.0f, 0.0f, 0.0f) };
		CHECK(AnimationClipData::sample(step, -1.0f).x == 0.0f);
		CHECK(AnimationClipData::sample(step, 0.99f).x == 0.0f);
		CHECK(AnimationClipData::sample(step, 1.5f).x == 1.0f);
		CHECK(AnimationClipData::sample(step, 5.0f).x == 2.0f);

		AnimationChannel linear = step;
		linear.interpolation = AnimationInterpolation::Linear;
		CHECK(AnimationClipData::sample(linear, 0.25f).x == doctest::Approx(0.25f));
		CHECK(AnimationClipData::sample(linear, 1.5f).x == doctest::Approx(1.5f));

		// Dönüş: 0 -> 90 derece Y; yarıda 45. İşareti ters quaternion da kısa yoldan.
		AnimationChannel rotation;
		rotation.property = AnimationProperty::Rotation;
		rotation.times = { 0.0f, 1.0f };
		rotation.values = { quatAxis({ 0, 1, 0 }, 0.0f), -quatAxis({ 0, 1, 0 }, 90.0f) };
		const glm::vec4 half = AnimationClipData::sample(rotation, 0.5f);
		const glm::vec4 expected = quatAxis({ 0, 1, 0 }, 45.0f);
		CHECK(std::abs(std::abs(glm::dot(half, expected)) - 1.0f) < 1.0e-4f);
		CHECK(glm::length(half) == doctest::Approx(1.0f));

		// Cubic spline: teğetler 0 ise uçlarda değerler, ortada yumuşak geçiş (smoothstep).
		AnimationChannel cubic;
		cubic.property = AnimationProperty::Position;
		cubic.interpolation = AnimationInterpolation::CubicSpline;
		cubic.times = { 0.0f, 2.0f };
		cubic.values = { glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f, 4.0f, 0.0f, 0.0f), glm::vec4(0.0f) };
		CHECK(AnimationClipData::sample(cubic, 0.0f).y == 0.0f);
		CHECK(AnimationClipData::sample(cubic, 1.0f).y == doctest::Approx(2.0f));
		CHECK(AnimationClipData::sample(cubic, 0.5f).y == doctest::Approx(4.0f * (3.0f * 0.0625f - 2.0f * 0.015625f)));
		CHECK(AnimationClipData::sample(cubic, 2.0f).y == doctest::Approx(4.0f));

		AnimationClipData clip;
		clip.channels = { step, cubic };
		clip.computeLength();
		CHECK(clip.length == 2.0f);
	}

	TEST_CASE("Worm.gltf: node ağacı, skin (eklemler, ağırlıklar, ters bağlama), animasyonlar ve yolları; önbellek gidip gelir") {
		std::string error;
		const std::optional<ModelData> model = ModelLoader::loadGLTF(wormPath(), &error);
		REQUIRE_MESSAGE(model, error);
		REQUIRE(model->nodes.size() == 6);
		CHECK(model->nodes[0].name == "Armature");
		CHECK(model->nodes[0].parent == -1);
		CHECK(model->nodes[1].name == "Bone0");
		CHECK(model->nodes[1].parent == 0);
		CHECK(model->nodes[4].name == "Bone3");
		CHECK(model->nodes[4].parent == 3);
		CHECK(model->nodes[2].translation.y == doctest::Approx(0.5f));
		CHECK(model->nodes[5].name == "Body");
		CHECK(model->nodes[5].mesh == 0);
		CHECK(model->nodes[5].skin == 0);

		REQUIRE(model->skins.size() == 1);
		CHECK(model->skins[0].joints == std::vector<uint32_t>{ 1, 2, 3, 4 });
		const MeshData& mesh = model->meshes[0];
		REQUIRE(mesh.isSkinned());
		CHECK(mesh.skin.size() == mesh.vertices.size());
		REQUIRE(mesh.inverseBindMatrices.size() == 4);
		CHECK(mesh.inverseBindMatrices[2][3].y == doctest::Approx(-1.0f));
		for (const SkinVertex& vertex : mesh.skin)
			CHECK(vertex.weights.x + vertex.weights.y + vertex.weights.z + vertex.weights.w == doctest::Approx(1.0f));
		// Tepedeki halka yalnızca son kemiğe bağlı.
		CHECK(mesh.skin.back().joints.x == 3);
		CHECK(mesh.skin.back().weights.x == doctest::Approx(1.0f));

		REQUIRE(model->animations.size() == 3);
		CHECK(model->animations[0].name == "Wave");
		CHECK(model->animations[0].length == doctest::Approx(2.0f));
		CHECK(model->animations[0].channels.size() == 3);
		CHECK(model->animations[0].channels[0].path == "Armature/Bone0/Bone1");
		CHECK(model->animations[0].channels[0].property == AnimationProperty::Rotation);
		CHECK(model->animations[2].name == "Bounce");
		CHECK(model->animations[2].channels[0].interpolation == AnimationInterpolation::CubicSpline);
		CHECK(model->animations[2].channels[0].values.size() == 9);

		// Import önbelleği (sürüm 2) aynı veriyi geri verir.
		const std::filesystem::path cache = std::filesystem::temp_directory_path() / "catalyst-animation-tests" / "Worm.cmodel";
		std::filesystem::create_directories(cache.parent_path());
		REQUIRE(ModelImporter::writeCache(cache, wormPath(), *model));
		const std::optional<ModelData> cached = ModelImporter::readCache(cache, wormPath());
		REQUIRE(cached);
		CHECK(cached->nodes.size() == model->nodes.size());
		CHECK(cached->nodes[3].name == "Bone2");
		CHECK(cached->skins[0].joints == model->skins[0].joints);
		CHECK(cached->meshes[0].skin.size() == mesh.skin.size());
		CHECK(cached->meshes[0].inverseBindMatrices == mesh.inverseBindMatrices);
		REQUIRE(cached->animations.size() == 3);
		CHECK(cached->animations[1].name == "Bend");
		CHECK(cached->animations[1].channels[2].path == model->animations[1].channels[2].path);
		CHECK(cached->animations[1].channels[2].values == model->animations[1].channels[2].values);
		std::error_code ec;
		std::filesystem::remove(cache, ec);
	}

	TEST_CASE("node adları kardeşler arasında tekil; '/' yol ayıracı olduğu için değiştirilir") {
		const std::string json = R"({"asset":{"version":"2.0"},
			"nodes":[{"name":"A","children":[1,2,3]},{"name":"Kol"},{"name":"Kol"},{"name":"Sol/Sağ"}],
			"scenes":[{"nodes":[0]}],"scene":0})";
		const std::filesystem::path directory = std::filesystem::temp_directory_path() / "catalyst-animation-tests";
		std::filesystem::create_directories(directory);
		const std::filesystem::path path = directory / "names.gltf";
		std::ofstream(path, std::ios::binary) << json;
		std::string error;
		const std::optional<ModelData> model = ModelLoader::loadGLTF(path, &error);
		REQUIRE_MESSAGE(model, error);
		REQUIRE(model->nodes.size() == 4);
		CHECK(model->nodes[1].name == "Kol");
		CHECK(model->nodes[2].name == "Kol (2)");
		CHECK(model->nodes[3].name == "Sol_Sağ");
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	TEST_CASE("model sahneye eklenince: node ağacı, kemiklere bağlı SkinnedMeshRenderer, kökte bütün klipleriyle Animator") {
		WormProject project("instantiate");
		Scene scene("Animasyon");
		const Entity root = instantiateModel(project.assets, scene, project.model);
		REQUIRE(root);
		CHECK(root.getName() == "Worm");
		const Entity armature = child(root, "Armature");
		const Entity bone0 = child(armature, "Bone0");
		const Entity bone3 = child(child(child(bone0, "Bone1"), "Bone2"), "Bone3");
		REQUIRE(bone3);
		CHECK(near(bone3.getTransform().getWorldPosition(), Vector3(0.0f, 1.5f, 0.0f)));
		const Entity body = child(root, "Body");
		REQUIRE(body);
		const SkinnedMeshRenderer* renderer = body.getComponent<SkinnedMeshRenderer>();
		REQUIRE(renderer);
		CHECK_FALSE(body.hasComponent<MeshRenderer>());
		REQUIRE(renderer->bones.size() == 4);
		CHECK(renderer->bones[0] == bone0);
		CHECK(renderer->bones[3] == bone3);
		CHECK(renderer->materials.size() == 1);
		const Animator* animator = root.getComponent<Animator>();
		REQUIRE(animator);
		REQUIRE(animator->clips.size() == 3);
		CHECK(animator->clips[0].getName() == "Wave");
		CHECK(animator->clips[1].getLength() == doctest::Approx(1.0f));
		CHECK(animator->playOnStart);

		// Skin matrisleri: bağlama duruşunda birim (köşeler yerinde); Bone1 dönünce üstündeki köşeler onunla döner.
		const std::shared_ptr<const MeshSkin> skin = project.assets.getMeshSkin(renderer->mesh.getID());
		REQUIRE(skin);
		CHECK(skin->getJointCount() == 4);
		SceneHost::updateTransforms(scene);
		std::vector<glm::mat4> matrices;
		AnimationSystem::computeSkinMatrices(scene, *renderer, *skin, glm::mat4(1.0f), matrices);
		REQUIRE(matrices.size() == 4);
		for (const glm::mat4& matrix : matrices)
			CHECK(glm::all(glm::epsilonEqual(matrix[3], glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), 1.0e-5f)));
		child(bone0, "Bone1").getTransform().rotation = Quaternion::angleAxis(90.0f, Vector3(0.0f, 0.0f, 1.0f));
		SceneHost::updateTransforms(scene);
		AnimationSystem::computeSkinMatrices(scene, *renderer, *skin, glm::mat4(1.0f), matrices);
		// Tepe (bağlamada 0,2,0; Bone3'e bağlı): Bone1 (0,0.5,0) etrafında Z'de 90 derece -> (-1.5, 0.5, 0)
		const glm::vec4 top = matrices[3] * glm::vec4(0.0f, 2.0f, 0.0f, 1.0f);
		CHECK(glm::all(glm::epsilonEqual(glm::vec3(top), glm::vec3(-1.5f, 0.5f, 0.0f), 1.0e-4f)));
		// Bone0'a bağlı köşeler yerinde
		const glm::vec4 bottom = matrices[0] * glm::vec4(0.0f, 0.1f, 0.0f, 1.0f);
		CHECK(glm::all(glm::epsilonEqual(glm::vec3(bottom), glm::vec3(0.0f, 0.1f, 0.0f), 1.0e-5f)));
		// Kemiği olmayan eklem: yedek matris (nesnenin kendi dünya matrisi)
		SkinnedMeshRenderer boneless = *renderer;
		boneless.bones.resize(2);
		const glm::mat4 fallback = glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f));
		AnimationSystem::computeSkinMatrices(scene, boneless, *skin, fallback, matrices);
		CHECK(matrices[3] == fallback);
	}

	TEST_CASE("Animator: oyun başında ilk klip döngüde; kemikler klibi izler; onStart'ta isPlaying; Edit'te çalmaz") {
		WormProject project("play");
		Scene scene("Animasyon");
		const Entity root = instantiateModel(project.assets, scene, project.model);
		const Entity bone1 = child(child(child(root, "Armature"), "Bone0"), "Bone1");
		REQUIRE(bone1);
		const std::shared_ptr<const AnimationClipData> wave = project.assets.getAnimationClip(root.getComponent<Animator>()->clips[0].getID());
		REQUIRE(wave);

		// Düzenleme modunda (updateEditor) animasyon yok.
		SceneHost::updateEditor(scene, Timestep(0.5f));
		CHECK(sameRotation(bone1.getTransform().rotation, glm::vec4(0, 0, 0, 1)));

		SceneHost::startRuntime(scene);
		const Animator* animator = root.getComponent<Animator>();
		CHECK(animator->isPlaying());
		CHECK(animator->isPlaying("Wave"));
		CHECK(animator->getCurrentClip().getName() == "Wave");
		CHECK(sameRotation(bone1.getTransform().rotation, AnimationClipData::sample(wave->channels[0], 0.0f)));
		run(scene, 0.5f);
		CHECK(animator->getTime() == doctest::Approx(0.5f).epsilon(0.02));
		CHECK(sameRotation(bone1.getTransform().rotation, AnimationClipData::sample(wave->channels[0], animator->getTime())));
		CHECK(animator->getNormalizedTime() == doctest::Approx(0.25f).epsilon(0.02));
		// Döngü: 2 sn'lik klip 2.5 sn sonra 0.5'te
		run(scene, 2.0f);
		CHECK(animator->getTime() == doctest::Approx(0.5f).epsilon(0.05));
		CHECK(animator->isPlaying());
	}

	TEST_CASE("Animator: adıyla oynatma, yumuşak geçiş, bir kez oynatma, durdurma, setTime, hız, aynı klip kesilmez") {
		WormProject project("control");
		Scene scene("Animasyon");
		const Entity root = instantiateModel(project.assets, scene, project.model);
		const Entity bone0 = child(child(root, "Armature"), "Bone0");
		const Entity bone1 = child(bone0, "Bone1");
		root.getComponent<Animator>()->playOnStart = false;
		SceneHost::startRuntime(scene);
		Animator* animator = root.getComponent<Animator>();
		CHECK_FALSE(animator->isPlaying());
		run(scene, 0.2f);
		CHECK(sameRotation(bone1.getTransform().rotation, glm::vec4(0, 0, 0, 1)));

		// Bend: 0.5 sn'de 30 derece X
		animator->play("Bend");
		CHECK(animator->isPlaying("Bend"));
		run(scene, 0.5f);
		CHECK(sameRotation(bone1.getTransform().rotation, quatAxis({ 1, 0, 0 }, 30.0f), 2.0e-3f));
		// Aynı klibi yeniden istemek kesmez (her frame çağrılabilir).
		const float time = animator->getTime();
		animator->play("Bend", 0.3f);
		CHECK(animator->getTime() == time);

		// Bir kez: sonunda durur, son karede kalır.
		animator->setTime(0.0f);
		animator->play("Bounce", 0.0f, false);
		run(scene, 0.5f);
		CHECK(bone0.getTransform().position.y == doctest::Approx(0.3f).epsilon(0.05));
		run(scene, 0.6f);
		CHECK_FALSE(animator->isPlaying());
		CHECK(animator->getTime() == doctest::Approx(1.0f));
		CHECK(bone0.getTransform().position.y == doctest::Approx(0.0f));

		// Yumuşak geçiş: Bend'den Wave'e 0.5 sn; yarıda ikisinin arası, sonra tamamen Wave.
		animator->play("Bend");
		animator->setTime(0.5f);
		run(scene, Frame);
		animator->stop();
		CHECK_FALSE(animator->isPlaying());
		const Quaternion held = bone1.getTransform().rotation;
		run(scene, 0.3f);
		CHECK(sameRotation(bone1.getTransform().rotation, glm::vec4(held.x, held.y, held.z, held.w)));	// durunca duruş kalır
		animator->play("Bend");
		animator->setTime(0.5f);
		run(scene, Frame);
		animator->play("Wave", 0.5f);
		CHECK(animator->isPlaying("Wave"));
		run(scene, 0.25f);
		const Quaternion blended = bone1.getTransform().rotation;
		const std::shared_ptr<const AnimationClipData> wave = project.assets.getAnimationClip(animator->clips[0].getID());
		const glm::vec4 pureWave = AnimationClipData::sample(wave->channels[0], animator->getTime());
		CHECK_FALSE(sameRotation(blended, pureWave, 1.0e-3f));
		run(scene, 0.4f);
		CHECK(sameRotation(bone1.getTransform().rotation, AnimationClipData::sample(wave->channels[0], animator->getTime()), 2.0e-3f));

		// Hız: 2 kat
		animator->speed = 2.0f;
		const float before = animator->getTime();
		run(scene, 0.25f);
		CHECK(std::fmod(animator->getTime() - before + 2.0f, 2.0f) == doctest::Approx(0.5f).epsilon(0.05));

		// Olmayan ad: uyarı, durum değişmez.
		animator->play("Yok");
		CHECK(animator->isPlaying("Wave"));
	}

	TEST_CASE("pasifleşen Animator durur, etkinleşince playOnStart yeniden; kopyanın durumu baştan") {
		WormProject project("active");
		Scene scene("Animasyon");
		const Entity root = instantiateModel(project.assets, scene, project.model);
		SceneHost::startRuntime(scene);
		run(scene, 0.3f);
		CHECK(root.getComponent<Animator>()->isPlaying());
		root.setActive(false);
		run(scene, Frame);
		CHECK_FALSE(root.getComponent<Animator>()->isPlaying());
		root.setActive(true);
		run(scene, Frame);
		CHECK(root.getComponent<Animator>()->isPlaying());
		CHECK(root.getComponent<Animator>()->getTime() < 0.05f);

		const Entity copy = scene.instantiate(root);
		CHECK_FALSE(copy.getComponent<Animator>()->isPlaying());	// durum kopyalanmaz
		run(scene, Frame);
		CHECK(copy.getComponent<Animator>()->isPlaying());
	}

	TEST_CASE("kemik referansları: instantiate ve Play kopyası kendi kemiklerini gösterir; sahne dosyasında gidip gelir; prefab örneği") {
		WormProject project("references");
		Scene scene("Animasyon");
		const Entity root = instantiateModel(project.assets, scene, project.model);
		const Entity body = child(root, "Body");
		const Entity bone2 = child(child(child(child(root, "Armature"), "Bone0"), "Bone1"), "Bone2");

		const Entity copy = scene.instantiate(root);
		const SkinnedMeshRenderer* copied = child(copy, "Body").getComponent<SkinnedMeshRenderer>();
		REQUIRE(copied);
		CHECK(copied->bones[2] != bone2);
		CHECK(copied->bones[2] == child(child(child(child(copy, "Armature"), "Bone0"), "Bone1"), "Bone2"));

		const std::unique_ptr<Scene> playCopy = SceneHost::copy(scene);
		const Entity playBody = playCopy->findByID(body.getID());
		REQUIRE(playBody);
		const Entity playBone = playBody.getComponent<SkinnedMeshRenderer>()->bones[2];
		CHECK(playBone.getScene() == playCopy.get());
		CHECK(playBone.getID() == bone2.getID());

		const std::string text = SceneSerializer::serialize(scene);
		Scene loaded("Yüklenen");
		REQUIRE(SceneSerializer::deserialize(loaded, text));
		const Entity loadedBody = loaded.findByID(body.getID());
		REQUIRE(loadedBody);
		const SkinnedMeshRenderer* loadedRenderer = loadedBody.getComponent<SkinnedMeshRenderer>();
		REQUIRE(loadedRenderer);
		REQUIRE(loadedRenderer->bones.size() == 4);
		CHECK(loadedRenderer->bones[2].getID() == bone2.getID());
		CHECK(loadedRenderer->bones[2].getScene() == &loaded);
		const Entity loadedRoot = loaded.findByID(root.getID());
		REQUIRE(loadedRoot.getComponent<Animator>());
		CHECK(loadedRoot.getComponent<Animator>()->clips.size() == 3);

		// Prefab: örneğin kemikleri örneğin kendi nesneleri.
		const UUID prefab = project.assets.createPrefab(PrefabUtility::createPrefabText(root), "Solucan");
		REQUIRE(prefab.isValid());
		const Entity instance = scene.instantiate(Prefab(prefab));
		REQUIRE(instance);
		const SkinnedMeshRenderer* instanced = child(instance, "Body").getComponent<SkinnedMeshRenderer>();
		REQUIRE(instanced);
		CHECK(instanced->bones[3] == child(child(child(child(child(instance, "Armature"), "Bone0"), "Bone1"), "Bone2"), "Bone3"));
	}
}
