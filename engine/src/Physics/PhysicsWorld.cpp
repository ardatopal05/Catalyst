#include "Physics/PhysicsWorld.h"
#include "Asset/AssetManager.h"
#include "Catalyst/Scene/Colliders.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/Transform.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Scene/SceneData.h"
#include "Scene/SceneHost.h"

// Jolt: Jolt.h her zaman ilk Jolt başlığı.
#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace Catalyst;

namespace {
	// --- Jolt'un süreç başına kurulumu (ilk dünyada) ---

	void joltTrace(const char* format, ...) {
		va_list arguments;
		va_start(arguments, format);
		char buffer[1024];
		std::vsnprintf(buffer, sizeof(buffer), format, arguments);
		va_end(arguments);
		CATALYST_CORE_TRACE("Jolt: {0}", buffer);
	}

#ifdef JPH_ENABLE_ASSERTS
	bool joltAssert(const char* expression, const char* message, const char* file, JPH::uint line) {
		CATALYST_CORE_ERROR("Jolt assert: {0} {1} ({2}:{3})", expression, message ? message : "", file, line);
		return false;	// kesme noktasında durma: log yeter
	}
#endif

	struct JoltRuntime {
		std::unique_ptr<JPH::JobSystemThreadPool> jobs;

		JoltRuntime() {
			JPH::RegisterDefaultAllocator();
			JPH::Trace = &joltTrace;
			JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = &joltAssert;)
			// Kütüphane ile motorun Jolt define'ları aynı olmalı (JPH_DEBUG, JPH_ENABLE_ASSERTS, JPH_DOUBLE_PRECISION...);
			// farklıysa yapılar uyuşmaz ve bellek sessizce bozulur. Ayrıntıyı Jolt kendisi Trace'e yazar.
			if (!JPH::VerifyJoltVersionID())
				CATALYST_CORE_CRITICAL("Jolt: kütüphane ile motorun Jolt define'ları farklı (bkz. third_party/README.md, CatalystJoltDefines)");
			JPH::Factory::sInstance = new JPH::Factory();
			JPH::RegisterTypes();
			const unsigned hardware = std::max(2u, std::thread::hardware_concurrency());
			jobs = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>(std::min(hardware - 1, 8u)));
		}
		~JoltRuntime() {
			jobs.reset();
			JPH::UnregisterTypes();
			delete JPH::Factory::sInstance;
			JPH::Factory::sInstance = nullptr;
		}
	};

	std::mutex s_runtimeMutex;
	std::unique_ptr<JoltRuntime> s_runtime;

	JoltRuntime& runtime() {
		std::lock_guard lock(s_runtimeMutex);
		if (!s_runtime)
			s_runtime = std::make_unique<JoltRuntime>();
		return *s_runtime;
	}

	PhysicsWorld* s_current = nullptr;

	// --- Katmanlar ---
	// Jolt nesne katmanı = kullanıcı katmanı * 2 + hareketli mi. Hareketsizler kendi aralarında hiç denenmez; diğer çiftler
	// projenin çarpışma matrisine göre.

	JPH::ObjectLayer makeObjectLayer(int layer, bool moving) {
		return static_cast<JPH::ObjectLayer>(std::clamp(layer, 0, LayerMask::Count - 1) * 2 + (moving ? 1 : 0));
	}
	int userLayerOf(JPH::ObjectLayer layer) { return static_cast<int>(layer >> 1); }
	bool isMovingLayer(JPH::ObjectLayer layer) { return (layer & 1) != 0; }

	namespace BroadPhaseLayers {
		constexpr JPH::BroadPhaseLayer NonMoving(0);
		constexpr JPH::BroadPhaseLayer Moving(1);
	}

	class BroadPhaseLayerMap final : public JPH::BroadPhaseLayerInterface {
	public:
		JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
		JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
			return isMovingLayer(layer) ? BroadPhaseLayers::Moving : BroadPhaseLayers::NonMoving;
		}
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
		const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
			return layer == BroadPhaseLayers::NonMoving ? "NonMoving" : "Moving";
		}
#endif
	};

	class ObjectVsBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
	public:
		bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhase) const override {
			return isMovingLayer(layer) || broadPhase == BroadPhaseLayers::Moving;
		}
	};

	class ObjectPairFilter final : public JPH::ObjectLayerPairFilter {
	public:
		explicit ObjectPairFilter(const PhysicsSettings& settings) : m_settings(settings) {}
		bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
			return (isMovingLayer(a) || isMovingLayer(b)) && m_settings.canCollide(userLayerOf(a), userLayerOf(b));
		}
	private:
		const PhysicsSettings& m_settings;
	};

	// --- Sorgu filtreleri ---

	class LayerMaskFilter final : public JPH::ObjectLayerFilter {
	public:
		explicit LayerMaskFilter(LayerMask mask) : m_mask(mask) {}
		bool ShouldCollide(JPH::ObjectLayer layer) const override { return m_mask.contains(userLayerOf(layer)); }
	private:
		LayerMask m_mask;
	};

	// Şekillerin kullanıcı verisi: trigger collider'dan mı (sorgular ve temaslar için; bileşik şekillerde parça parça).
	constexpr uint64_t TriggerShape = 1;

	class TriggerBodyFilter final : public JPH::BodyFilter {
	public:
		explicit TriggerBodyFilter(bool hitTriggers) : m_hitTriggers(hitTriggers) {}
		bool ShouldCollideLocked(const JPH::Body& body) const override { return m_hitTriggers || !body.IsSensor(); }
	private:
		bool m_hitTriggers;
	};

	class TriggerShapeFilter final : public JPH::ShapeFilter {
	public:
		explicit TriggerShapeFilter(bool hitTriggers) : m_hitTriggers(hitTriggers) {}
		bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID&) const override {
			return m_hitTriggers || (shape->GetUserData() & TriggerShape) == 0;
		}
		bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape, const JPH::SubShapeID&) const override {
			return m_hitTriggers || (shape->GetUserData() & TriggerShape) == 0;
		}
	private:
		bool m_hitTriggers;
	};

	// --- Dönüşümler ---

	JPH::Vec3 toJolt(const Vector3& v) { return JPH::Vec3(v.x, v.y, v.z); }
	JPH::Quat toJolt(const Quaternion& q) {
		const JPH::Quat value(q.x, q.y, q.z, q.w);
		return value.LengthSq() > 1.0e-12f ? value.Normalized() : JPH::Quat::sIdentity();
	}
	Vector3 fromJolt(JPH::Vec3Arg v) { return Vector3(v.GetX(), v.GetY(), v.GetZ()); }
	Quaternion fromJolt(JPH::QuatArg q) { return Quaternion(q.GetX(), q.GetY(), q.GetZ(), q.GetW()); }

	constexpr float DegreesToRadians = 0.017453292519943295f;

	// --- Sahnedeki gövdenin durumu (motorun içinde; kayıt defterinde yok, kopyalanmaz, kaydedilmez) ---

	struct PhysicsBodyState {
		JPH::BodyID id;
		uint64_t key = 0;
		JPH::EMotionType motion = JPH::EMotionType::Static;
		Vector3 previousPosition, currentPosition;
		Quaternion previousRotation, currentRotation;
		Vector3 writtenPosition;		// Transform'a son yazılan (script'in taşıyıp taşımadığını anlamak için)
		Quaternion writtenRotation;
		bool teleport = false;
	};

	// Değişiklik anahtarı: gövdeyi yeniden kurmayı gerektiren her şey.
	struct KeyBuilder {
		uint64_t hash = 0xCBF29CE484222325ull;
		template<typename T>
		void add(const T& value) {
			const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
			for (size_t i = 0; i < sizeof(T); ++i) {
				hash ^= bytes[i];
				hash *= 0x100000001B3ull;
			}
		}
		void add(const Vector3& v) { add(v.x); add(v.y); add(v.z); }
	};

	float maxAbs(const Vector3& v) { return std::max({ std::abs(v.x), std::abs(v.y), std::abs(v.z) }); }

	// --- Temaslar: Jolt'un dinleyicisi (birden çok iş parçacığından) kayıt tutar, adım bitince ana thread işler ---

	struct ContactRecord {
		enum class Kind : uint8_t { Added, Persisted, Removed };
		Kind kind = Kind::Added;
		uint32_t body1 = 0, body2 = 0;	// BodyID (index + sıra)
		uint32_t subShape1 = 0, subShape2 = 0;
		bool trigger = false;			// Removed'da bilinmez (Added'da saklanan kullanılır)
		Vector3 point;
		Vector3 normal;				// gövde 1'den 2'ye
		Vector3 relativeVelocity;	// gövde 1'in 2'ye göre hızı
	};

	class ContactRecorder final : public JPH::ContactListener {
	public:
		void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override {
			record(ContactRecord::Kind::Added, body1, body2, manifold, settings);
		}
		void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override {
			record(ContactRecord::Kind::Persisted, body1, body2, manifold, settings);
		}
		void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
			ContactRecord removed;
			removed.kind = ContactRecord::Kind::Removed;
			removed.body1 = pair.GetBody1ID().GetIndexAndSequenceNumber();
			removed.body2 = pair.GetBody2ID().GetIndexAndSequenceNumber();
			removed.subShape1 = pair.GetSubShapeID1().GetValue();
			removed.subShape2 = pair.GetSubShapeID2().GetValue();
			std::lock_guard lock(m_mutex);
			m_records.push_back(removed);
		}

		std::vector<ContactRecord> take() {
			std::lock_guard lock(m_mutex);
			std::vector<ContactRecord> records;
			records.swap(m_records);
			return records;
		}
	private:
		void record(ContactRecord::Kind kind, const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
			JPH::ContactSettings& settings) {
			// Bir nesnenin trigger parçası (trigger olan ve olmayan collider'lar birlikte): o temas çarpışmaz.
			const bool partTrigger = (body1.GetShape()->GetSubShapeUserData(manifold.mSubShapeID1) & TriggerShape) != 0
				|| (body2.GetShape()->GetSubShapeUserData(manifold.mSubShapeID2) & TriggerShape) != 0;
			if (partTrigger)
				settings.mIsSensor = true;
			ContactRecord contact;
			contact.kind = kind;
			contact.body1 = body1.GetID().GetIndexAndSequenceNumber();
			contact.body2 = body2.GetID().GetIndexAndSequenceNumber();
			contact.subShape1 = manifold.mSubShapeID1.GetValue();
			contact.subShape2 = manifold.mSubShapeID2.GetValue();
			contact.trigger = partTrigger || body1.IsSensor() || body2.IsSensor();
			if (!manifold.mRelativeContactPointsOn1.empty()) {
				const JPH::RVec3 on1 = manifold.GetWorldSpaceContactPointOn1(0);
				const JPH::RVec3 on2 = manifold.GetWorldSpaceContactPointOn2(0);
				contact.point = fromJolt((on1 + on2) * 0.5f);
			}
			contact.normal = fromJolt(manifold.mWorldSpaceNormal);
			contact.relativeVelocity = fromJolt(body1.GetLinearVelocity() - body2.GetLinearVelocity());
			std::lock_guard lock(m_mutex);
			m_records.push_back(contact);
		}

		std::mutex m_mutex;
		std::vector<ContactRecord> m_records;
	};

	// Bir nesne çiftinin teması (a < b, entity tanıtıcıları). Aynı çiftte tetik ve katı temas ayrı tutulur (bir nesnede
	// trigger olan ve olmayan collider'lar).
	struct ContactPair {
		uint32_t a = 0, b = 0;
		bool trigger = false;
		int count = 0;				// sürmekte olan alt şekil temasları
		bool sleeping = false;		// nesneler uyuduğu için Jolt temasları bıraktı: ayrılma sayılmaz
		int wakeChecks = 0;			// uyanık ama temas yeniden gelmedi: kaç adımdır (2 olunca Exit)
		Vector3 point, normal, relativeVelocity;	// normal b'den a'ya, hız a'nın b'ye göre
	};

	using PairKey = std::tuple<uint32_t, uint32_t, bool>;					// a, b, tetik mi
	using SubShapeKey = std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>;	// gövde 1, alt şekil 1, gövde 2, alt şekil 2

	// Sorgu sonucu için bulunan gövdenin entity'si (gövdenin kullanıcı verisi).
	entt::entity entityOf(const JPH::Body& body) {
		return static_cast<entt::entity>(static_cast<uint32_t>(body.GetUserData()));
	}

	// Şekil sorgularında başlangıçta zaten değen nesneler sayılmaz (Unity gibi): en yakın gerçek çarpma.
	class FirstCastHitCollector final : public JPH::CastShapeCollector {
	public:
		void AddHit(const JPH::ShapeCastResult& result) override {
			if (result.mFraction <= 0.0f)
				return;
			if (!hadHit || result.mFraction < hit.mFraction) {
				hit = result;
				hadHit = true;
				UpdateEarlyOutFraction(result.mFraction);
			}
		}
		JPH::ShapeCastResult hit;
		bool hadHit = false;
	};
}

struct PhysicsWorld::Impl {
	// İlk üye: Jolt'un bellek fonksiyonları ve fabrikası, aşağıdaki Jolt nesneleri kurulmadan önce hazır olmalı.
	struct RuntimeGuard {
		RuntimeGuard() { runtime(); }
	} runtimeGuard;
	PhysicsWorld& owner;
	Scene& scene;
	PhysicsSettings settings;
	BroadPhaseLayerMap broadPhaseLayers;
	ObjectVsBroadPhaseFilter objectVsBroadPhase;
	ObjectPairFilter objectPairs{ settings };
	ContactRecorder contacts;	// sistemden önce kurulur, sonra yıkılır
	JPH::TempAllocatorImpl temp{ 16 * 1024 * 1024 };
	JPH::PhysicsSystem system;
	bool broadPhaseOptimized = false;
	bool destroying = false;

	// Temas olayları
	std::unordered_map<uint32_t, uint32_t> bodyEntities;	// BodyID -> entity (silinen gövdeler bir adım daha kalır)
	std::vector<uint32_t> retiredBodies;					// silinen gövdeler (Removed olayları gelince haritadan çıkar)
	std::map<PairKey, ContactPair> pairs;
	std::map<SubShapeKey, bool> subShapeContacts;	// sürmekte olan alt şekil temasları ve tetik olup olmadıkları
	std::vector<PhysicsEvent> events;

	// Gövdesi kurulamayanlar (mesh'i yükleniyor) ve bir kez yazılan uyarılar.
	std::unordered_set<uint32_t> pending;
	std::set<std::pair<uint32_t, int>> warned;
	// Mesh şekilleri önbelleği (aynı mesh'i kullanan nesneler bir kez kurar): çarpışma mesh'i, dışbükey mi, trigger mı (yaprak
	// şeklin kullanıcı verisi: temaslar bileşik şekillerde trigger parçayı yaprağından tanır).
	using MeshShapeKey = std::tuple<const CollisionMesh*, bool, bool>;
	std::map<MeshShapeKey, std::pair<std::shared_ptr<const CollisionMesh>, JPH::RefConst<JPH::Shape>>> meshShapes;

	Impl(PhysicsWorld& world, Scene& target, const PhysicsSettings& physicsSettings) : owner(world), scene(target), settings(physicsSettings) {
		system.Init(65536, 0, 65536, 10240, broadPhaseLayers, objectVsBroadPhase, objectPairs);
		system.SetGravity(toJolt(settings.gravity));
		// Jolt'un varsayılanı 2 cm gömülmeye izin verir: küçük nesnelerde zemine batmış görünür. 5 mm (Unity ~1 cm).
		JPH::PhysicsSettings joltSettings = system.GetPhysicsSettings();
		joltSettings.mPenetrationSlop = 0.005f;
		system.SetPhysicsSettings(joltSettings);
		system.SetContactListener(&contacts);
		SceneHost::getRegistry(scene).on_destroy<PhysicsBodyState>().connect<&Impl::onStateDestroyed>(*this);
	}

	~Impl() {
		destroying = true;
		entt::registry& registry = SceneHost::getRegistry(scene);
		registry.on_destroy<PhysicsBodyState>().disconnect<&Impl::onStateDestroyed>(*this);
		for (const auto [entity, state] : registry.view<PhysicsBodyState>().each()) {
			JPH::BodyInterface& bodies = system.GetBodyInterface();
			bodies.RemoveBody(state.id);
			bodies.DestroyBody(state.id);
			if (RigidBody* rigidBody = registry.try_get<RigidBody>(entity))
				PhysicsWorld::setLink(*rigidBody, nullptr, UINT32_MAX);
		}
		registry.clear<PhysicsBodyState>();
		system.SetContactListener(nullptr);
	}

	void onStateDestroyed(entt::registry& registry, entt::entity entity) {
		const PhysicsBodyState& state = registry.get<PhysicsBodyState>(entity);
		JPH::BodyInterface& bodies = system.GetBodyInterface();
		// Üstünde uyuyan nesneler varsa uyansın (yoksa havada kalırlar).
		const JPH::AABox bounds = bodies.GetTransformedShape(state.id).GetWorldSpaceBounds();
		bodies.RemoveBody(state.id);
		bodies.DestroyBody(state.id);
		retiredBodies.push_back(state.id.GetIndexAndSequenceNumber());
		if (!destroying && bounds.IsValid()) {
			JPH::AABox expanded = bounds;
			expanded.ExpandBy(JPH::Vec3::sReplicate(0.05f));
			bodies.ActivateBodiesInAABox(expanded, JPH::BroadPhaseLayerFilter(), JPH::ObjectLayerFilter());
		}
		if (RigidBody* rigidBody = registry.try_get<RigidBody>(entity))
			PhysicsWorld::setLink(*rigidBody, nullptr, UINT32_MAX);
	}

	static bool hasPhysics(const entt::registry& registry, entt::entity entity) {
		return registry.any_of<RigidBody, BoxCollider, SphereCollider, CapsuleCollider, MeshCollider>(entity);
	}

	void warnOnce(entt::entity entity, int kind, const std::string& message) {
		if (warned.insert({ static_cast<uint32_t>(entity), kind }).second)
			CATALYST_CORE_WARN("{0}", message);
	}

	// MeshCollider'ın mesh'i: kendisinde boşsa MeshRenderer'ınki.
	static UUID meshOf(const entt::registry& registry, entt::entity entity, const MeshCollider& collider) {
		if (collider.mesh.getID().isValid())
			return collider.mesh.getID();
		const MeshRenderer* renderer = registry.try_get<MeshRenderer>(entity);
		return renderer ? renderer->mesh.getID() : UUID::invalid();
	}

	static std::shared_ptr<const CollisionMesh> collisionMeshOf(const entt::registry& registry, entt::entity entity, const MeshCollider& collider) {
		AssetManager* assets = AssetManager::getCurrent();
		const UUID mesh = meshOf(registry, entity, collider);
		return assets && mesh.isValid() ? assets->getCollisionMesh(mesh) : nullptr;
	}

	uint64_t computeKey(const entt::registry& registry, entt::entity entity, const Vector3& scale) const {
		KeyBuilder key;
		key.add(scale);
		key.add(registry.get<NameComponent>(entity).layer);
		if (const RigidBody* body = registry.try_get<RigidBody>(entity)) {
			key.add(uint8_t(1));
			key.add(body->type);
			key.add(body->mass);
			key.add(body->friction);
			key.add(body->bounciness);
			key.add(body->linearDamping);
			key.add(body->angularDamping);
			key.add(body->useGravity);
			key.add(body->freezeRotationX);
			key.add(body->freezeRotationY);
			key.add(body->freezeRotationZ);
		}
		if (const BoxCollider* box = registry.try_get<BoxCollider>(entity)) {
			key.add(uint8_t(2));
			key.add(box->size);
			key.add(box->center);
			key.add(box->isTrigger);
		}
		if (const SphereCollider* sphere = registry.try_get<SphereCollider>(entity)) {
			key.add(uint8_t(3));
			key.add(sphere->radius);
			key.add(sphere->center);
			key.add(sphere->isTrigger);
		}
		if (const CapsuleCollider* capsule = registry.try_get<CapsuleCollider>(entity)) {
			key.add(uint8_t(4));
			key.add(capsule->radius);
			key.add(capsule->height);
			key.add(capsule->center);
			key.add(capsule->isTrigger);
		}
		if (const MeshCollider* mesh = registry.try_get<MeshCollider>(entity)) {
			key.add(uint8_t(5));
			key.add(meshOf(registry, entity, *mesh).getValue());
			key.add(mesh->convex);
			key.add(mesh->isTrigger);
			// Mesh yeniden yüklenince (dosya değişti) yeni kopya: gövde yeniden kurulur.
			key.add(reinterpret_cast<uintptr_t>(collisionMeshOf(registry, entity, *mesh).get()));
		}
		return key.hash;
	}

	// Ölçeksiz mesh şekli (önbellekten).
	JPH::RefConst<JPH::Shape> buildMeshShape(const std::shared_ptr<const CollisionMesh>& data, bool convex, bool trigger, std::string& error) {
		const MeshShapeKey cacheKey{ data.get(), convex, trigger };
		if (const auto it = meshShapes.find(cacheKey); it != meshShapes.end())
			return it->second.second;
		JPH::Ref<JPH::ShapeSettings> shapeSettings;
		if (convex) {
			JPH::Array<JPH::Vec3> points;
			points.reserve(data->positions.size());
			for (const glm::vec3& p : data->positions)
				points.push_back(JPH::Vec3(p.x, p.y, p.z));
			shapeSettings = new JPH::ConvexHullShapeSettings(points);
		}
		else {
			JPH::VertexList vertices;
			vertices.reserve(data->positions.size());
			for (const glm::vec3& p : data->positions)
				vertices.push_back(JPH::Float3(p.x, p.y, p.z));
			JPH::IndexedTriangleList triangles;
			triangles.reserve(data->indices.size() / 3);
			for (size_t i = 0; i + 2 < data->indices.size(); i += 3)
				triangles.push_back(JPH::IndexedTriangle(data->indices[i], data->indices[i + 1], data->indices[i + 2]));
			shapeSettings = new JPH::MeshShapeSettings(std::move(vertices), std::move(triangles));
		}
		shapeSettings->mUserData = trigger ? TriggerShape : 0;
		const JPH::ShapeSettings::ShapeResult result = shapeSettings->Create();
		if (result.HasError()) {
			error = result.GetError().c_str();
			return nullptr;
		}
		meshShapes[cacheKey] = { data, result.Get() };
		return result.Get();
	}

	enum class ShapeStatus { Ready, Pending, Failed };

	// Nesnenin collider'larından şekil (dünya ölçeğiyle). Collider yoksa boş şekil. dynamic: dışbükey olmayan mesh olmaz.
	// sensor: bütün parçalar trigger; mixedTriggers: trigger olan ve olmayan parçalar birlikte.
	JPH::RefConst<JPH::Shape> buildShape(const entt::registry& registry, entt::entity entity, const Vector3& scale, bool dynamic, bool& sensor,
		bool& mixedTriggers, ShapeStatus& status) {
		status = ShapeStatus::Ready;
		struct Part {
			JPH::RefConst<JPH::Shape> shape;
			Vector3 offset;
			bool trigger = false;
		};
		std::vector<Part> parts;
		const std::string entityName = SceneHost::makeEntity(scene, entity).getName();
		const auto create = [&](JPH::ShapeSettings* raw, bool trigger) -> JPH::RefConst<JPH::Shape> {
			JPH::Ref<JPH::ShapeSettings> shapeSettings = raw;
			shapeSettings->mUserData = trigger ? TriggerShape : 0;
			const JPH::ShapeSettings::ShapeResult result = shapeSettings->Create();
			if (result.HasError()) {
				CATALYST_CORE_WARN("Fizik: '{0}' için şekil oluşturulamadı: {1}", entityName, result.GetError().c_str());
				return nullptr;
			}
			return result.Get();
		};
		const Vector3 absScale(std::abs(scale.x), std::abs(scale.y), std::abs(scale.z));
		const auto offsetOf = [&](const Vector3& center) { return Vector3(center.x * scale.x, center.y * scale.y, center.z * scale.z); };
		if (const BoxCollider* box = registry.try_get<BoxCollider>(entity)) {
			const Vector3 half(std::max(std::abs(box->size.x) * absScale.x * 0.5f, 0.005f), std::max(std::abs(box->size.y) * absScale.y * 0.5f, 0.005f),
				std::max(std::abs(box->size.z) * absScale.z * 0.5f, 0.005f));
			const float convexRadius = std::min(JPH::cDefaultConvexRadius, std::min({ half.x, half.y, half.z }) * 0.5f);
			if (JPH::RefConst<JPH::Shape> shape = create(new JPH::BoxShapeSettings(toJolt(half), convexRadius), box->isTrigger))
				parts.push_back({ shape, offsetOf(box->center), box->isTrigger });
		}
		if (const SphereCollider* sphere = registry.try_get<SphereCollider>(entity)) {
			if (JPH::RefConst<JPH::Shape> shape = create(new JPH::SphereShapeSettings(std::max(sphere->radius * maxAbs(scale), 0.005f)), sphere->isTrigger))
				parts.push_back({ shape, offsetOf(sphere->center), sphere->isTrigger });
		}
		if (const CapsuleCollider* capsule = registry.try_get<CapsuleCollider>(entity)) {
			const float radius = std::max(capsule->radius * std::max(absScale.x, absScale.z), 0.005f);
			const float halfCylinder = std::max(capsule->height * absScale.y * 0.5f - radius, 0.001f);
			if (JPH::RefConst<JPH::Shape> shape = create(new JPH::CapsuleShapeSettings(halfCylinder, radius), capsule->isTrigger))
				parts.push_back({ shape, offsetOf(capsule->center), capsule->isTrigger });
		}
		if (const MeshCollider* meshCollider = registry.try_get<MeshCollider>(entity)) {
			const UUID meshID = meshOf(registry, entity, *meshCollider);
			AssetManager* assets = AssetManager::getCurrent();
			const std::shared_ptr<const CollisionMesh> data = collisionMeshOf(registry, entity, *meshCollider);
			if (!data) {
				if (assets && meshID.isValid() && assets->isLoading(meshID)) {
					status = ShapeStatus::Pending;	// yükleniyor: bir sonraki eşitlemede tekrar
					return nullptr;
				}
				warnOnce(entity, 1, std::format("Fizik: '{0}' nesnesinin MeshCollider'ının mesh'i yok (MeshCollider'a ya da MeshRenderer'a mesh verin).",
					entityName));
			}
			else if (data->positions.size() < 4 || data->indices.size() < 3) {
				warnOnce(entity, 2, std::format("Fizik: '{0}' nesnesinin MeshCollider mesh'i şekil için çok küçük.", entityName));
			}
			else {
				bool convex = meshCollider->convex;
				if (!convex && dynamic) {
					convex = true;
					warnOnce(entity, 3, std::format("Fizik: '{0}' Dynamic bir RigidBody'de dışbükey olmayan MeshCollider kullanıyor; dışbükey şekil "
						"kullanıldı (MeshCollider > Convex'i açın ya da RigidBody'yi Kinematic yapın).", entityName));
				}
				std::string error;
				if (JPH::RefConst<JPH::Shape> unscaled = buildMeshShape(data, convex, meshCollider->isTrigger, error)) {
					// Ölçek: mesh ve dışbükey şekil her eksende ayrı ölçeklenebilir. Sıfır ölçek olmaz.
					const Vector3 safeScale(std::abs(scale.x) < 1.0e-4f ? 1.0e-4f : scale.x, std::abs(scale.y) < 1.0e-4f ? 1.0e-4f : scale.y,
						std::abs(scale.z) < 1.0e-4f ? 1.0e-4f : scale.z);
					JPH::RefConst<JPH::Shape> shape;
					if (safeScale == Vector3::one)
						shape = unscaled;
					else
						shape = create(new JPH::ScaledShapeSettings(unscaled, toJolt(safeScale)), meshCollider->isTrigger);
					if (shape)
						parts.push_back({ shape, Vector3::zero, meshCollider->isTrigger });
				}
				else {
					warnOnce(entity, 4, std::format("Fizik: '{0}' için mesh şekli kurulamadı: {1}", entityName, error));
				}
			}
		}

		bool allTriggers = true, anyTrigger = false;
		for (const Part& part : parts) {
			allTriggers &= part.trigger;
			anyTrigger |= part.trigger;
		}
		sensor = !parts.empty() && allTriggers;
		mixedTriggers = anyTrigger && !allTriggers;

		if (parts.empty())
			return create(new JPH::EmptyShapeSettings(), false);
		if (parts.size() == 1) {
			if (parts[0].offset == Vector3::zero)
				return parts[0].shape;
			return create(new JPH::RotatedTranslatedShapeSettings(toJolt(parts[0].offset), JPH::Quat::sIdentity(), parts[0].shape), parts[0].trigger);
		}
		auto* compound = new JPH::StaticCompoundShapeSettings();
		for (const Part& part : parts)
			compound->AddShape(toJolt(part.offset), JPH::Quat::sIdentity(), part.shape);
		return create(compound, false);
	}

	// Gövdeyi kurar. Mesh'i yükleniyorsa false (bir sonraki eşitlemede tekrar denenir).
	bool createBody(entt::registry& registry, entt::entity entity, uint64_t key, const Vector3* keepVelocity, const Vector3* keepAngular) {
		const Entity handle = SceneHost::makeEntity(scene, entity);
		const Transform& transform = handle.getTransform();
		const Vector3 scale = transform.getWorldScale();
		RigidBody* rigidBody = registry.try_get<RigidBody>(entity);
		const BodyType type = rigidBody ? rigidBody->type : BodyType::Static;
		const JPH::EMotionType motion = type == BodyType::Dynamic ? JPH::EMotionType::Dynamic
			: type == BodyType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static;
		bool sensor = false, mixedTriggers = false;
		ShapeStatus status = ShapeStatus::Ready;
		const JPH::RefConst<JPH::Shape> shape = buildShape(registry, entity, scale, motion == JPH::EMotionType::Dynamic, sensor, mixedTriggers, status);
		if (!shape) {
			if (status == ShapeStatus::Pending)
				pending.insert(static_cast<uint32_t>(entity));
			return false;
		}
		pending.erase(static_cast<uint32_t>(entity));
		const Vector3 position = transform.getWorldPosition();
		const Quaternion rotation = transform.getWorldRotation();

		const int layer = registry.get<NameComponent>(entity).layer;
		JPH::BodyCreationSettings body(shape, toJolt(position), toJolt(rotation), motion, makeObjectLayer(layer, motion != JPH::EMotionType::Static));
		body.mUserData = static_cast<uint64_t>(static_cast<uint32_t>(entity));
		body.mIsSensor = sensor;
		body.mCollideKinematicVsNonDynamic = sensor;	// kinematik trigger statikleri de görsün
		// Aynı yöndeki temaslar birleştirilirse trigger parçanın teması katı parçanınkini yutar (ve içinden geçilir).
		body.mUseManifoldReduction = !mixedTriggers;
		if (rigidBody) {
			body.mFriction = std::max(rigidBody->friction, 0.0f);
			body.mRestitution = std::clamp(rigidBody->bounciness, 0.0f, 1.0f);
			body.mLinearDamping = std::max(rigidBody->linearDamping, 0.0f);
			body.mAngularDamping = std::max(rigidBody->angularDamping, 0.0f);
			body.mGravityFactor = rigidBody->useGravity ? 1.0f : 0.0f;
			if (motion == JPH::EMotionType::Dynamic) {
				const float mass = std::max(rigidBody->mass, 0.001f);
				const bool empty = shape->GetSubType() == JPH::EShapeSubType::Empty;
				body.mOverrideMassProperties = empty ? JPH::EOverrideMassProperties::MassAndInertiaProvided : JPH::EOverrideMassProperties::CalculateInertia;
				body.mMassPropertiesOverride.mMass = mass;
				if (empty)
					body.mMassPropertiesOverride.mInertia = JPH::Mat44::sScale(mass * 0.1f);
				JPH::EAllowedDOFs dofs = JPH::EAllowedDOFs::All;
				if (rigidBody->freezeRotationX)
					dofs &= ~JPH::EAllowedDOFs::RotationX;
				if (rigidBody->freezeRotationY)
					dofs &= ~JPH::EAllowedDOFs::RotationY;
				if (rigidBody->freezeRotationZ)
					dofs &= ~JPH::EAllowedDOFs::RotationZ;
				body.mAllowedDOFs = dofs;
			}
			else if (motion == JPH::EMotionType::Kinematic) {
				// Kinematik gövdenin kütlesi kullanılmaz; dışbükey olmayan mesh'in hacmi olmadığı için verilir.
				body.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
				body.mMassPropertiesOverride.mMass = 1.0f;
				body.mMassPropertiesOverride.mInertia = JPH::Mat44::sIdentity();
			}
		}
		else {
			body.mFriction = 0.5f;
		}
		JPH::BodyInterface& bodies = system.GetBodyInterface();
		const JPH::BodyID id = bodies.CreateAndAddBody(body, motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
		if (id.IsInvalid()) {
			CATALYST_CORE_ERROR("Fizik: '{0}' için gövde oluşturulamadı (gövde sınırı?).", handle.getName());
			return false;
		}
		broadPhaseOptimized = false;
		bodyEntities[id.GetIndexAndSequenceNumber()] = static_cast<uint32_t>(entity);
		PhysicsBodyState& state = registry.emplace<PhysicsBodyState>(entity);
		state.id = id;
		state.key = key;
		state.motion = motion;
		state.previousPosition = state.currentPosition = state.writtenPosition = position;
		state.previousRotation = state.currentRotation = state.writtenRotation = rotation;

		if (rigidBody) {
			PhysicsWorld::setLink(*rigidBody, &owner, id.GetIndexAndSequenceNumber());
			if (motion == JPH::EMotionType::Dynamic) {
				Detail::PhysicsBodyLink& link = PhysicsWorld::getLink(*rigidBody);
				Vector3 velocity = keepVelocity ? *keepVelocity : Vector3::zero;
				Vector3 angular = keepAngular ? *keepAngular : Vector3::zero;
				if (link.hasPendingVelocity)
					velocity = link.pendingVelocity;
				if (link.hasPendingAngularVelocity)
					angular = link.pendingAngularVelocity * DegreesToRadians;
				velocity = velocity + link.pendingVelocityChange;
				bodies.SetLinearAndAngularVelocity(id, toJolt(velocity), toJolt(angular));
				link.hasPendingVelocity = link.hasPendingAngularVelocity = false;
				link.pendingVelocityChange = Vector3::zero;
			}
		}
		return true;
	}

	// --- Temas olayları ---

	bool isAsleep(const entt::registry& registry, uint32_t entity) const {
		const auto handle = static_cast<entt::entity>(entity);
		if (!registry.valid(handle))
			return false;
		const PhysicsBodyState* state = registry.try_get<PhysicsBodyState>(handle);
		return state && !system.GetBodyInterface().IsActive(state->id);
	}

	void emit(PhysicsEvent::Type collision, PhysicsEvent::Type trigger, const ContactPair& pair) {
		PhysicsEvent event;
		event.type = pair.trigger ? trigger : collision;
		event.a = pair.a;
		event.b = pair.b;
		event.point = pair.point;
		event.normal = pair.normal;
		event.relativeVelocity = pair.relativeVelocity;
		events.push_back(event);
	}

	void processContacts(const std::vector<uint32_t>& retiredBeforeStep) {
		using Type = PhysicsEvent::Type;
		const entt::registry& registry = SceneHost::getRegistry(scene);
		struct Touch {
			int startCount = 0;
			bool startSleeping = false;
			bool added = false;
		};
		std::map<PairKey, Touch> touched;
		for (const ContactRecord& record : contacts.take()) {
			// Alt şekil temasının türü: Added'da saklanır, Removed'da oradan bulunur.
			const SubShapeKey subKey{ record.body1, record.subShape1, record.body2, record.subShape2 };
			bool trigger = record.trigger;
			if (record.kind == ContactRecord::Kind::Added) {
				subShapeContacts[subKey] = trigger;
			}
			else if (record.kind == ContactRecord::Kind::Removed) {
				const auto sub = subShapeContacts.find(subKey);
				if (sub == subShapeContacts.end())
					continue;
				trigger = sub->second;
				subShapeContacts.erase(sub);
			}
			const auto first = bodyEntities.find(record.body1);
			const auto second = bodyEntities.find(record.body2);
			if (first == bodyEntities.end() || second == bodyEntities.end() || first->second == second->second)
				continue;
			// Çift a < b olarak tutulur; normal b'den a'ya, hız a'nın b'ye göre.
			const bool swapped = first->second > second->second;
			const uint32_t a = swapped ? second->second : first->second;
			const uint32_t b = swapped ? first->second : second->second;
			const PairKey key{ a, b, trigger };
			auto it = pairs.find(key);
			if (it == pairs.end()) {
				if (record.kind != ContactRecord::Kind::Added)
					continue;
				it = pairs.emplace(key, ContactPair{ a, b, trigger }).first;
			}
			ContactPair& pair = it->second;
			const auto [touch, inserted] = touched.try_emplace(key);
			if (inserted) {
				touch->second.startCount = pair.count;
				touch->second.startSleeping = pair.sleeping;
			}
			if (record.kind == ContactRecord::Kind::Removed) {
				pair.count = std::max(pair.count - 1, 0);
				continue;
			}
			if (record.kind == ContactRecord::Kind::Added) {
				++pair.count;
				touch->second.added = true;
			}
			pair.point = record.point;
			pair.normal = swapped ? record.normal : -record.normal;
			pair.relativeVelocity = swapped ? -record.relativeVelocity : record.relativeVelocity;
		}

		std::set<PairKey> entered;
		for (const auto& [key, touch] : touched) {
			const auto it = pairs.find(key);
			if (it == pairs.end())
				continue;
			ContactPair& pair = it->second;
			const bool wasTouching = touch.startCount > 0 || touch.startSleeping;
			if (pair.count > 0) {
				if (pair.sleeping) {
					pair.sleeping = false;	// uyandı ve hâlâ değiyor: yeni temas değil
					pair.wakeChecks = 0;
				}
				else if (!wasTouching) {
					emit(Type::CollisionEnter, Type::TriggerEnter, pair);
					entered.insert(key);
				}
			}
			else if (touch.startCount > 0) {
				// Temas bitti. İki taraf da uyuyorsa (ya da biri statik) Jolt uyku yüzünden bıraktı: ayrılma değil.
				if (isAsleep(registry, pair.a) && isAsleep(registry, pair.b)) {
					pair.sleeping = true;
					pair.wakeChecks = 0;
				}
				else {
					emit(Type::CollisionExit, Type::TriggerExit, pair);
					pairs.erase(it);
				}
			}
			else if (!pair.sleeping) {
				pairs.erase(it);
			}
		}

		// Uyuyan çiftler: biri silindiyse ya da uyanıp temas geri gelmediyse ayrıldılar.
		for (auto it = pairs.begin(); it != pairs.end();) {
			ContactPair& pair = it->second;
			if (!pair.sleeping) {
				++it;
				continue;
			}
			const auto validBody = [&](uint32_t entity) {
				const auto handle = static_cast<entt::entity>(entity);
				return registry.valid(handle) && registry.all_of<PhysicsBodyState>(handle);
			};
			bool exit = !validBody(pair.a) || !validBody(pair.b);
			if (!exit && (!isAsleep(registry, pair.a) || !isAsleep(registry, pair.b)))
				exit = ++pair.wakeChecks >= 2;	// uyandığı adımda temas bazen bir adım sonra gelir
			if (exit) {
				emit(Type::CollisionExit, Type::TriggerExit, pair);
				it = pairs.erase(it);
			}
			else {
				++it;
			}
		}

		// Stay: süren (uyumayan) temaslar, bu adımda başlayanlar hariç.
		for (const auto& [key, pair] : pairs) {
			if (pair.count > 0 && !pair.sleeping && !entered.contains(key))
				emit(Type::CollisionStay, Type::TriggerStay, pair);
		}

		// Bu adımdan önce silinen gövdelerin Removed olayları geldi: haritalardan çıkabilirler.
		for (const uint32_t body : retiredBeforeStep)
			bodyEntities.erase(body);
		if (!retiredBeforeStep.empty()) {
			const std::unordered_set<uint32_t> retired(retiredBeforeStep.begin(), retiredBeforeStep.end());
			std::erase_if(subShapeContacts, [&](const auto& entry) {
				return retired.contains(std::get<0>(entry.first)) || retired.contains(std::get<2>(entry.first));
			});
		}
	}

	// --- Sorgular ---

	RaycastHit makeHit(const JPH::BodyID& id, const JPH::SubShapeID& subShape, const Vector3& point, float distance, const Vector3* normal) const {
		RaycastHit hit;
		hit.point = point;
		hit.distance = distance;
		JPH::BodyLockRead lock(system.GetBodyLockInterface(), id);
		if (lock.Succeeded()) {
			const JPH::Body& body = lock.GetBody();
			const entt::entity entity = entityOf(body);
			if (SceneHost::getRegistry(scene).valid(entity))
				hit.entity = SceneHost::makeEntity(scene, entity);
			hit.normal = normal ? *normal : fromJolt(body.GetWorldSpaceSurfaceNormal(subShape, toJolt(point)));
		}
		return hit;
	}

	bool castShape(const JPH::Shape& shape, const JPH::Mat44& start, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers,
		RaycastHit* hit) const {
		const float length = direction.length();
		if (length < 1.0e-6f || !(maxDistance > 0.0f))
			return false;
		const float distance = std::min(maxDistance, Physics::MaxDistance);
		const Vector3 sweep = direction * (distance / length);
		const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(&shape, JPH::Vec3::sReplicate(1.0f), start, toJolt(sweep));
		JPH::ShapeCastSettings castSettings;
		FirstCastHitCollector collector;
		const LayerMaskFilter layerFilter(layers);
		const TriggerBodyFilter bodyFilter(hitTriggers);
		const TriggerShapeFilter shapeFilter(hitTriggers);
		system.GetNarrowPhaseQuery().CastShape(cast, castSettings, JPH::RVec3::sZero(), collector, JPH::BroadPhaseLayerFilter(), layerFilter, bodyFilter,
			shapeFilter);
		if (!collector.hadHit)
			return false;
		if (hit) {
			const JPH::Vec3 axis = collector.hit.mPenetrationAxis;
			const Vector3 normal = axis.LengthSq() > 1.0e-12f ? fromJolt(-axis.Normalized()) : -sweep.normalized();
			*hit = makeHit(collector.hit.mBodyID2, collector.hit.mSubShapeID2, fromJolt(collector.hit.mContactPointOn2), collector.hit.mFraction * distance,
				&normal);
		}
		return true;
	}

	std::vector<Entity> overlap(const JPH::Shape& shape, const JPH::Mat44& transform, LayerMask layers, bool hitTriggers) const {
		JPH::CollideShapeSettings collideSettings;
		JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
		const LayerMaskFilter layerFilter(layers);
		const TriggerBodyFilter bodyFilter(hitTriggers);
		const TriggerShapeFilter shapeFilter(hitTriggers);
		system.GetNarrowPhaseQuery().CollideShape(&shape, JPH::Vec3::sReplicate(1.0f), transform, collideSettings, JPH::RVec3::sZero(), collector,
			JPH::BroadPhaseLayerFilter(), layerFilter, bodyFilter, shapeFilter);
		std::vector<Entity> result;
		std::unordered_set<uint32_t> seen;
		const entt::registry& registry = SceneHost::getRegistry(scene);
		for (const JPH::CollideShapeResult& hit : collector.mHits) {
			if (!seen.insert(hit.mBodyID2.GetIndexAndSequenceNumber()).second)
				continue;
			JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID2);
			if (!lock.Succeeded())
				continue;
			const entt::entity entity = entityOf(lock.GetBody());
			if (registry.valid(entity))
				result.push_back(SceneHost::makeEntity(scene, entity));
		}
		return result;
	}
};

PhysicsWorld::PhysicsWorld(Scene& scene, const PhysicsSettings& settings) : m_impl(std::make_unique<Impl>(*this, scene, settings)) {}

PhysicsWorld::~PhysicsWorld() {
	if (s_current == this)
		s_current = nullptr;
}

const PhysicsSettings& PhysicsWorld::getSettings() const {
	return m_impl->settings;
}

void PhysicsWorld::setLink(RigidBody& body, PhysicsWorld* world, uint32_t id) {
	body.m_link.world = world;
	body.m_link.body = id;
}

Detail::PhysicsBodyLink& PhysicsWorld::getLink(RigidBody& body) {
	return body.m_link;
}

void PhysicsWorld::syncBodies() {
	CATALYST_PROFILE_FUNCTION();
	Impl& impl = *m_impl;
	entt::registry& registry = SceneHost::getRegistry(impl.scene);
	JPH::BodyInterface& bodies = impl.system.GetBodyInterface();

	// 1) Fizik bileşeni kalmayan ya da pasifleşen nesnelerin gövdeleri
	std::vector<entt::entity> stale;
	for (const auto [entity, state] : registry.view<PhysicsBodyState>().each()) {
		if (!Impl::hasPhysics(registry, entity) || !isActiveInHierarchy(registry, entity))
			stale.push_back(entity);
	}
	for (const entt::entity entity : stale)
		registry.remove<PhysicsBodyState>(entity);

	// 2) Fizik bileşeni olan aktif nesneler
	std::vector<entt::entity> candidates;
	for (const entt::entity entity : registry.view<RigidBody>())
		candidates.push_back(entity);
	for (const entt::entity entity : registry.view<BoxCollider>())
		candidates.push_back(entity);
	for (const entt::entity entity : registry.view<SphereCollider>())
		candidates.push_back(entity);
	for (const entt::entity entity : registry.view<CapsuleCollider>())
		candidates.push_back(entity);
	for (const entt::entity entity : registry.view<MeshCollider>())
		candidates.push_back(entity);
	std::sort(candidates.begin(), candidates.end());
	candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

	// Artık aday olmayan bekleyenler (silindi, bileşeni kalktı)
	std::erase_if(impl.pending, [&](uint32_t entity) {
		const auto handle = static_cast<entt::entity>(entity);
		return !registry.valid(handle) || !Impl::hasPhysics(registry, handle);
	});

	for (const entt::entity entity : candidates) {
		if (!isActiveInHierarchy(registry, entity))
			continue;
		const Entity handle = SceneHost::makeEntity(impl.scene, entity);
		const Transform& transform = handle.getTransform();
		const uint64_t key = impl.computeKey(registry, entity, transform.getWorldScale());
		PhysicsBodyState* state = registry.try_get<PhysicsBodyState>(entity);
		if (!state || state->key != key) {
			// Yeni ya da değişti: yeniden kur (dinamikse hızı korunur).
			Vector3 velocity, angular;
			const bool keep = state && state->motion == JPH::EMotionType::Dynamic;
			if (keep) {
				velocity = fromJolt(bodies.GetLinearVelocity(state->id));
				angular = fromJolt(bodies.GetAngularVelocity(state->id));
			}
			if (state)
				registry.remove<PhysicsBodyState>(entity);
			impl.createBody(registry, entity, key, keep ? &velocity : nullptr, keep ? &angular : nullptr);
			continue;
		}
		const Vector3 position = transform.getWorldPosition();
		const Quaternion rotation = transform.getWorldRotation();
		switch (state->motion) {
		case JPH::EMotionType::Static:
			if (position != state->currentPosition || rotation != state->currentRotation) {
				bodies.SetPositionAndRotation(state->id, toJolt(position), toJolt(rotation), JPH::EActivation::DontActivate);
				state->previousPosition = state->currentPosition = state->writtenPosition = position;
				state->previousRotation = state->currentRotation = state->writtenRotation = rotation;
			}
			break;
		case JPH::EMotionType::Kinematic:
			// Hedefe bir adımda varacak hızla: yoldaki dinamik gövdeleri iter.
			bodies.MoveKinematic(state->id, toJolt(position), toJolt(rotation), impl.settings.fixedTimestep);
			break;
		case JPH::EMotionType::Dynamic:
			if (state->teleport || position != state->writtenPosition || rotation != state->writtenRotation) {
				bodies.SetPositionAndRotation(state->id, toJolt(position), toJolt(rotation), JPH::EActivation::Activate);
				state->previousPosition = state->currentPosition = state->writtenPosition = position;
				state->previousRotation = state->currentRotation = state->writtenRotation = rotation;
				state->teleport = false;
			}
			break;
		}
	}
	if (!impl.broadPhaseOptimized) {
		impl.system.OptimizeBroadPhase();
		impl.broadPhaseOptimized = true;
	}
}

void PhysicsWorld::step(float deltaTime) {
	CATALYST_PROFILE_FUNCTION();
	Impl& impl = *m_impl;
	// Bu adımdan önce silinen gövdeler: Removed olayları bu adımda gelir, sonra haritadan çıkarlar.
	std::vector<uint32_t> retired;
	retired.swap(impl.retiredBodies);
	const JPH::EPhysicsUpdateError error = impl.system.Update(deltaTime, 1, &impl.temp, runtime().jobs.get());
	if (error != JPH::EPhysicsUpdateError::None)
		CATALYST_CORE_WARN("Fizik adımı sınırlara takıldı (kod {0}): çok fazla temas ya da gövde çifti.", static_cast<uint32_t>(error));
	// Yumuşatma için son iki adımın pozu
	entt::registry& registry = SceneHost::getRegistry(impl.scene);
	const JPH::BodyInterface& bodies = impl.system.GetBodyInterface();
	for (const auto [entity, state] : registry.view<PhysicsBodyState>().each()) {
		if (state.motion == JPH::EMotionType::Static)
			continue;
		JPH::RVec3 position;
		JPH::Quat rotation;
		bodies.GetPositionAndRotation(state.id, position, rotation);
		state.previousPosition = state.currentPosition;
		state.previousRotation = state.currentRotation;
		state.currentPosition = fromJolt(position);
		state.currentRotation = fromJolt(rotation);
	}
	impl.processContacts(retired);
}

std::vector<PhysicsEvent> PhysicsWorld::takeEvents() {
	std::vector<PhysicsEvent> events;
	events.swap(m_impl->events);
	return events;
}

void PhysicsWorld::writeTransforms(float alpha) {
	CATALYST_PROFILE_FUNCTION();
	Impl& impl = *m_impl;
	entt::registry& registry = SceneHost::getRegistry(impl.scene);
	const float t = std::clamp(alpha, 0.0f, 1.0f);
	for (const auto [entity, state] : registry.view<PhysicsBodyState>().each()) {
		if (state.motion != JPH::EMotionType::Dynamic)
			continue;
		Transform& transform = SceneHost::makeEntity(impl.scene, entity).getTransform();
		if (transform.getWorldPosition() != state.writtenPosition || transform.getWorldRotation() != state.writtenRotation) {
			state.teleport = true;	// script taşıdı: üzerine yazma, bir sonraki adımda gövde oraya ışınlanır
			continue;
		}
		transform.setWorldPosition(Vector3::lerp(state.previousPosition, state.currentPosition, t));
		transform.setWorldRotation(Quaternion::slerp(state.previousRotation, state.currentRotation, t));
		state.writtenPosition = transform.getWorldPosition();
		state.writtenRotation = transform.getWorldRotation();
	}
}

size_t PhysicsWorld::getBodyCount() const {
	return m_impl->system.GetNumBodies();
}

size_t PhysicsWorld::getActiveBodyCount() const {
	return m_impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
}

size_t PhysicsWorld::getPendingBodyCount() const {
	return m_impl->pending.size();
}

Vector3 PhysicsWorld::getGravity() const {
	return fromJolt(m_impl->system.GetGravity());
}

void PhysicsWorld::setGravity(const Vector3& gravity) {
	m_impl->system.SetGravity(toJolt(gravity));
	// Uyuyan gövdeler yeni yerçekimini görsün.
	JPH::BodyIDVector ids;
	m_impl->system.GetBodies(ids);
	m_impl->system.GetBodyInterface().ActivateBodies(ids.data(), static_cast<int>(ids.size()));
}

// --- Sorgular ---

bool PhysicsWorld::raycast(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers, RaycastHit* hit) const {
	const float length = direction.length();
	if (length < 1.0e-6f || !(maxDistance > 0.0f))
		return false;
	const float distance = std::min(maxDistance, Physics::MaxDistance);
	const Vector3 ray = direction * (distance / length);
	const JPH::RRayCast cast(toJolt(origin), toJolt(ray));
	JPH::RayCastSettings castSettings;
	castSettings.mTreatConvexAsSolid = false;	// içinden başlanan collider görülmez (arka yüzler atlanır)
	JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> collector;
	const LayerMaskFilter layerFilter(layers);
	const TriggerBodyFilter bodyFilter(hitTriggers);
	const TriggerShapeFilter shapeFilter(hitTriggers);
	m_impl->system.GetNarrowPhaseQuery().CastRay(cast, castSettings, collector, JPH::BroadPhaseLayerFilter(), layerFilter, bodyFilter, shapeFilter);
	if (!collector.HadHit())
		return false;
	if (hit) {
		const float fraction = collector.mHit.mFraction;
		*hit = m_impl->makeHit(collector.mHit.mBodyID, collector.mHit.mSubShapeID2, origin + ray * fraction, fraction * distance, nullptr);
	}
	return true;
}

std::vector<RaycastHit> PhysicsWorld::raycastAll(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers,
	bool hitTriggers) const {
	std::vector<RaycastHit> result;
	const float length = direction.length();
	if (length < 1.0e-6f || !(maxDistance > 0.0f))
		return result;
	const float distance = std::min(maxDistance, Physics::MaxDistance);
	const Vector3 ray = direction * (distance / length);
	const JPH::RRayCast cast(toJolt(origin), toJolt(ray));
	JPH::RayCastSettings castSettings;
	castSettings.mTreatConvexAsSolid = false;
	JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
	const LayerMaskFilter layerFilter(layers);
	const TriggerBodyFilter bodyFilter(hitTriggers);
	const TriggerShapeFilter shapeFilter(hitTriggers);
	m_impl->system.GetNarrowPhaseQuery().CastRay(cast, castSettings, collector, JPH::BroadPhaseLayerFilter(), layerFilter, bodyFilter, shapeFilter);
	collector.Sort();
	std::unordered_set<uint32_t> seen;
	for (const JPH::RayCastResult& hit : collector.mHits) {
		if (!seen.insert(hit.mBodyID.GetIndexAndSequenceNumber()).second)
			continue;	// her nesne bir kez (en yakın çarpması)
		result.push_back(m_impl->makeHit(hit.mBodyID, hit.mSubShapeID2, origin + ray * hit.mFraction, hit.mFraction * distance, nullptr));
	}
	return result;
}

bool PhysicsWorld::sphereCast(const Vector3& origin, float radius, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers,
	RaycastHit* hit) const {
	JPH::SphereShape sphere(std::max(radius, 0.001f));
	sphere.SetEmbedded();
	return m_impl->castShape(sphere, JPH::Mat44::sTranslation(toJolt(origin)), direction, maxDistance, layers, hitTriggers, hit);
}

bool PhysicsWorld::boxCast(const Vector3& center, const Vector3& size, const Quaternion& rotation, const Vector3& direction, float maxDistance,
	LayerMask layers, bool hitTriggers, RaycastHit* hit) const {
	const JPH::Vec3 half = JPH::Vec3::sMax(toJolt(Vector3(std::abs(size.x), std::abs(size.y), std::abs(size.z)) * 0.5f), JPH::Vec3::sReplicate(0.001f));
	JPH::BoxShape box(half, 0.0f);
	box.SetEmbedded();
	return m_impl->castShape(box, JPH::Mat44::sRotationTranslation(toJolt(rotation), toJolt(center)), direction, maxDistance, layers, hitTriggers, hit);
}

std::vector<Entity> PhysicsWorld::overlapSphere(const Vector3& center, float radius, LayerMask layers, bool hitTriggers) const {
	JPH::SphereShape sphere(std::max(radius, 0.001f));
	sphere.SetEmbedded();
	return m_impl->overlap(sphere, JPH::Mat44::sTranslation(toJolt(center)), layers, hitTriggers);
}

std::vector<Entity> PhysicsWorld::overlapBox(const Vector3& center, const Vector3& size, const Quaternion& rotation, LayerMask layers, bool hitTriggers) const {
	const JPH::Vec3 half = JPH::Vec3::sMax(toJolt(Vector3(std::abs(size.x), std::abs(size.y), std::abs(size.z)) * 0.5f), JPH::Vec3::sReplicate(0.001f));
	JPH::BoxShape box(half, 0.0f);
	box.SetEmbedded();
	return m_impl->overlap(box, JPH::Mat44::sRotationTranslation(toJolt(rotation), toJolt(center)), layers, hitTriggers);
}

// --- RigidBody ---

void PhysicsWorld::addForce(uint32_t body, const Vector3& force, ForceMode mode, float mass) {
	JPH::BodyInterface& bodies = m_impl->system.GetBodyInterface();
	const JPH::BodyID id(body);
	if (bodies.GetMotionType(id) != JPH::EMotionType::Dynamic)
		return;
	const float bodyMass = std::max(mass, 0.001f);
	switch (mode) {
	case ForceMode::Force: bodies.AddForce(id, toJolt(force)); break;
	case ForceMode::Acceleration: bodies.AddForce(id, toJolt(force * bodyMass)); break;
	case ForceMode::Impulse: bodies.AddImpulse(id, toJolt(force)); break;
	case ForceMode::VelocityChange: bodies.AddImpulse(id, toJolt(force * bodyMass)); break;
	}
}

Vector3 PhysicsWorld::getVelocity(uint32_t body) const {
	return fromJolt(m_impl->system.GetBodyInterface().GetLinearVelocity(JPH::BodyID(body)));
}

void PhysicsWorld::setVelocity(uint32_t body, const Vector3& velocity) {
	m_impl->system.GetBodyInterface().SetLinearVelocity(JPH::BodyID(body), toJolt(velocity));
}

Vector3 PhysicsWorld::getAngularVelocity(uint32_t body) const {
	return fromJolt(m_impl->system.GetBodyInterface().GetAngularVelocity(JPH::BodyID(body))) * (1.0f / DegreesToRadians);
}

void PhysicsWorld::setAngularVelocity(uint32_t body, const Vector3& degreesPerSecond) {
	m_impl->system.GetBodyInterface().SetAngularVelocity(JPH::BodyID(body), toJolt(degreesPerSecond * DegreesToRadians));
}

// --- Geçerli dünya ---

PhysicsWorld* PhysicsWorld::getCurrent() {
	return s_current;
}

PhysicsWorld::CurrentScope::CurrentScope(PhysicsWorld* world) : m_previous(s_current) {
	s_current = world;
}

PhysicsWorld::CurrentScope::~CurrentScope() {
	s_current = m_previous;
}

void PhysicsWorld::shutdownRuntime() {
	std::lock_guard lock(s_runtimeMutex);
	s_runtime.reset();
}

// --- RigidBody'nin script API'si (Catalyst/Scene/RigidBody.h) ---

void RigidBody::addForce(const Vector3& force, ForceMode mode) {
	if (m_link.world && m_link.body != UINT32_MAX) {
		m_link.world->addForce(m_link.body, force, mode, mass);
		return;
	}
	// Gövde henüz yok (ör. bileşen bu frame eklendi): anlık olanlar saklanır, gövde kurulunca uygulanır.
	if (mode == ForceMode::Impulse)
		m_link.pendingVelocityChange = m_link.pendingVelocityChange + force * (1.0f / std::max(mass, 0.001f));
	else if (mode == ForceMode::VelocityChange)
		m_link.pendingVelocityChange = m_link.pendingVelocityChange + force;
}

Vector3 RigidBody::getVelocity() const {
	if (m_link.world && m_link.body != UINT32_MAX)
		return m_link.world->getVelocity(m_link.body);
	return m_link.hasPendingVelocity ? m_link.pendingVelocity : Vector3::zero;
}

void RigidBody::setVelocity(const Vector3& velocity) {
	if (m_link.world && m_link.body != UINT32_MAX) {
		m_link.world->setVelocity(m_link.body, velocity);
		return;
	}
	m_link.pendingVelocity = velocity;
	m_link.hasPendingVelocity = true;
}

Vector3 RigidBody::getAngularVelocity() const {
	if (m_link.world && m_link.body != UINT32_MAX)
		return m_link.world->getAngularVelocity(m_link.body);
	return m_link.hasPendingAngularVelocity ? m_link.pendingAngularVelocity : Vector3::zero;
}

void RigidBody::setAngularVelocity(const Vector3& degreesPerSecond) {
	if (m_link.world && m_link.body != UINT32_MAX) {
		m_link.world->setAngularVelocity(m_link.body, degreesPerSecond);
		return;
	}
	m_link.pendingAngularVelocity = degreesPerSecond;
	m_link.hasPendingAngularVelocity = true;
}

// --- Kullanıcı API'si: Physics (Catalyst/Physics.h) ---

namespace {
	PhysicsWorld* queryWorld(const char* function) {
		PhysicsWorld* world = PhysicsWorld::getCurrent();
		if (!world) {
			static bool warned = false;
			if (!warned) {
				warned = true;
				CATALYST_CORE_WARN("Physics::{0}: fizik yalnızca oyun çalışırken (Play) sorgulanabilir; sonuç boş.", function);
			}
		}
		return world;
	}
}

bool Physics::raycast(const Vector3& origin, const Vector3& direction, RaycastHit& hit, float maxDistance, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("raycast");
	return world && world->raycast(origin, direction, maxDistance, layers, hitTriggers, &hit);
}

bool Physics::raycast(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("raycast");
	return world && world->raycast(origin, direction, maxDistance, layers, hitTriggers, nullptr);
}

std::vector<RaycastHit> Physics::raycastAll(const Vector3& origin, const Vector3& direction, float maxDistance, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("raycastAll");
	return world ? world->raycastAll(origin, direction, maxDistance, layers, hitTriggers) : std::vector<RaycastHit>{};
}

bool Physics::sphereCast(const Vector3& origin, float radius, const Vector3& direction, RaycastHit& hit, float maxDistance, LayerMask layers,
	bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("sphereCast");
	return world && world->sphereCast(origin, radius, direction, maxDistance, layers, hitTriggers, &hit);
}

bool Physics::boxCast(const Vector3& center, const Vector3& size, const Quaternion& rotation, const Vector3& direction, RaycastHit& hit,
	float maxDistance, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("boxCast");
	return world && world->boxCast(center, size, rotation, direction, maxDistance, layers, hitTriggers, &hit);
}

std::vector<Entity> Physics::overlapSphere(const Vector3& center, float radius, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("overlapSphere");
	return world ? world->overlapSphere(center, radius, layers, hitTriggers) : std::vector<Entity>{};
}

std::vector<Entity> Physics::overlapBox(const Vector3& center, const Vector3& size, const Quaternion& rotation, LayerMask layers, bool hitTriggers) {
	const PhysicsWorld* world = queryWorld("overlapBox");
	return world ? world->overlapBox(center, size, rotation, layers, hitTriggers) : std::vector<Entity>{};
}

Vector3 Physics::getGravity() {
	const PhysicsWorld* world = PhysicsWorld::getCurrent();
	return world ? world->getGravity() : PhysicsSettings::getProject().gravity;
}

void Physics::setGravity(const Vector3& gravity) {
	if (PhysicsWorld* world = queryWorld("setGravity"))
		world->setGravity(gravity);
}
