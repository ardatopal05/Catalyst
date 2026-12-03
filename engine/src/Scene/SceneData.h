#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Animator.h"
#include "Catalyst/Scene/AudioSource.h"
#include "Catalyst/Scene/Behaviour.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/Colliders.h"
#include "Catalyst/Scene/Light.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/RigidBody.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/SkinnedMeshRenderer.h"
#include "Catalyst/Scene/Transform.h"
#include "Catalyst/Scene/UI.h"
#include "Catalyst/UUID.h"

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Sahnenin motor içi verisi: EnTT registry'si ve kullanıcının görmediği bileşenler. Kullanıcı başlıkları EnTT görmez
// (roadmap ilke 12); EnTT'ye yalnızca bu başlık üzerinden erişilir.

// Transform, ait olduğu entity'yi bilir (dünya uzayı sorguları için). EnTT bir bileşeni silerken sondakini boşluğa
// taşır (swap-and-pop); Transform'un kopyası bu bağı taşımadığı için Transform'lar hiç taşınmamalı.
template<typename EntityType>
struct entt::component_traits<Catalyst::Transform, EntityType> {
	using element_type = Catalyst::Transform;
	using entity_type = EntityType;
	static constexpr bool in_place_delete = true;
	static constexpr std::size_t page_size = ENTT_PACKED_PAGE;
};

namespace Catalyst {
	class AudioWorld;
	class PhysicsWorld;
	struct PrefabData;

	struct IDComponent {
		UUID id;
	};

	struct NameComponent {
		std::string name;
		std::string tag;
		bool active = true;	// kendisi (Unity: activeSelf)
		uint8_t layer = 0;	// 0..31 (LayerMask)
	};

	// Hiyerarşi: çift yönlü kardeş listesi. Kökler de sahnenin kök listesinde aynı şekilde bağlıdır (sıra korunur).
	struct RelationshipComponent {
		entt::entity parent = entt::null;
		entt::entity firstChild = entt::null;
		entt::entity lastChild = entt::null;
		entt::entity previousSibling = entt::null;
		entt::entity nextSibling = entt::null;
		uint32_t childCount = 0;
	};

	// TransformSystem'in önbelleği: render ve culling'in kullandığı dünya matrisleri ve hiyerarşideki aktiflik.
	// Yerel değerler değişmediyse (ve parent'ı değişmediyse) matrisler yeniden hesaplanmaz.
	struct WorldTransformComponent {
		glm::mat4 world{ 1.0f };
		glm::mat4 normalMatrix{ 1.0f };	// transpose(inverse(world))
		Vector3 cachedPosition;
		Quaternion cachedRotation;
		Vector3 cachedScale;
		bool activeInHierarchy = true;
		bool initialized = false;
	};

	struct ScriptInstance {
		std::unique_ptr<Behaviour> behaviour;
		const Detail::BehaviourType* type = nullptr;
		bool created = false;			// onCreate çağrıldı
		bool started = false;			// onStart çağrıldı
		bool pendingRemoval = false;	// script'ler çalışırken kaldırıldı; frame sonunda silinecek
	};

	// Entity'nin Behaviour'ları, eklenme sırasıyla. Yalnızca taşınabilir: kopyalamayı EnTT'ye açıkça kapatmak gerek
	// (std::vector'ün kopya constructor'ı kısıtsız olduğu için yoksa kopyalanabilir sanılıyor).
	struct ScriptComponent {
		std::vector<ScriptInstance> scripts;

		ScriptComponent() = default;
		ScriptComponent(ScriptComponent&&) = default;
		ScriptComponent& operator=(ScriptComponent&&) = default;
		ScriptComponent(const ScriptComponent&) = delete;
		ScriptComponent& operator=(const ScriptComponent&) = delete;
	};

	// Sahne dosyasından okunup tipi bulunamayan bileşen ve script'ler (ör. adı değişmiş ya da derlenmemiş bir script):
	// veri kaybolmasın diye YAML metni olarak saklanır, sahne kaydedilince olduğu gibi geri yazılır.
	struct UnresolvedDataComponent {
		std::vector<std::pair<std::string, std::string>> components;	// tip adı, YAML
		std::vector<std::string> behaviours;							// YAML (type alanı dahil)
	};

	// Bir prefab örneğinin parçası olan entity (örneğin her entity'sinde). Kimlikler: kök = instance; diğerleri prefab içi
	// kimlikten türetilir (PrefabUtility::deriveId). Kökte data: örneğin en son eşitlendiği prefab verisi (prefab değişince
	// override'lar buna göre bulunur).
	struct PrefabInstanceComponent {
		UUID prefab = UUID::invalid();		// asset
		UUID instance = UUID::invalid();	// örneğin kökünün kimliği
		UUID source = UUID::invalid();		// prefab içi kimlik
		std::shared_ptr<const PrefabData> data;	// yalnızca kökte
	};

	// Prefab'ı bulunamayan örneğin yer tutucusu: sahne dosyasındaki kaydı olduğu gibi saklanır ve geri yazılır.
	struct MissingPrefabComponent {
		std::string yaml;
	};

	// Oyun arayüzünün girdi durumu (Play; UISystem): basılı tutulan ve klavye / gamepad ile seçili buton.
	struct UIInputState {
		entt::entity pressed = entt::null;		// fareyle basıldı (bırakılınca üstündeyse tıklanır)
		entt::entity keyPressed = entt::null;	// Enter / Boşluk / gamepad A ile basıldı
		entt::entity selected = entt::null;		// klavye / gamepad ile seçili
		bool stickNeutral = true;				// sol çubuk ortada: bir sonraki itiş bir adım gezer
	};

	struct SceneData {
		Scene* owner = nullptr;
		entt::registry registry;
		std::string name;
		Environment environment;
		std::unordered_map<UUID, entt::entity> entitiesByID;
		entt::entity firstRoot = entt::null;
		entt::entity lastRoot = entt::null;
		size_t rootCount = 0;
		// Hiyerarşi ya da aktiflik değiştikçe artar; TransformSystem en son hangisini işlediğini tutar.
		uint64_t hierarchyVersion = 1;
		uint64_t transformsVersion = 0;

		bool running = false;
		// >0 iken (script'ler çalışırken) silmeler ve Behaviour kaldırmaları frame sonuna ertelenir.
		uint32_t deferDepth = 0;
		// >0 iken (entity'ler metinden kuruluyor: prefab örneği, yapıştırma) eklenen Behaviour'ların onCreate'i çağrılmaz;
		// alanları okunduktan sonra çağıran yapar.
		uint32_t loadDepth = 0;
		std::vector<entt::entity> pendingDestroys;
		std::vector<entt::entity> pendingBehaviourRemovals;
		UIInputState ui;

		// Ses dünyası: sahne çalışırken (Play). Kayıt defterine dokunmadan yok olur.
		std::shared_ptr<AudioWorld> audio;
		// Fizik dünyası: sahne çalışırken (Play) ya da editörde Simulate'teyken. Kayıt defterinden sonra yok edilmeli (gövdeleri
		// kayıt defterindeki durumlardan siler): bu yüzden son üye.
		std::shared_ptr<PhysicsWorld> physics;
	};

	// --- Hiyerarşi yardımcıları (Scene/Hierarchy.cpp) ---

	// child'ı parent'ın (null: sahnenin kökü) çocuk listesinin sonuna ekler. child hiçbir listede olmamalı.
	void attachToParent(SceneData& data, entt::entity child, entt::entity parent);
	// child'ı parent'ın çocuk listesinde before'un önüne ekler (before null ise sona). child hiçbir listede olmamalı.
	void insertBeforeSibling(SceneData& data, entt::entity child, entt::entity parent, entt::entity before);
	// child'ı bulunduğu listeden çıkarır (parent'ı null olur).
	void detachFromParent(SceneData& data, entt::entity child);
	bool isDescendantOf(const entt::registry& registry, entt::entity entity, entt::entity ancestor);
	// entity ve bütün alt ağacı, önce-ebeveyn (pre-order) sırasıyla.
	void collectSubtree(const entt::registry& registry, entt::entity root, std::vector<entt::entity>& out);
	bool isActiveInHierarchy(const entt::registry& registry, entt::entity entity);

	// --- Transform (Scene/TransformSystem.cpp) ---

	glm::mat4 computeLocalMatrix(const Transform& transform);
	// Hiyerarşiyi yukarı yürüyerek (önbellek kullanmadan, her zaman güncel).
	glm::mat4 computeWorldMatrix(const entt::registry& registry, entt::entity entity);
	// Parent'ların dönüşlerinin çarpımı (ölçeksiz).
	Quaternion computeParentWorldRotation(const entt::registry& registry, entt::entity entity);
	// Bütün WorldTransformComponent'leri günceller (değişenleri ve altlarını).
	void updateWorldTransforms(SceneData& data);
}
