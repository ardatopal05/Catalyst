#include "Physics/PhysicsWorld.h"
#include "Catalyst/Scene/Colliders.h"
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
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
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
#include <mutex>
#include <thread>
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

	// --- Katmanlar: statik gövdeler kendi aralarında çarpışmaz (9.1b'de kullanıcı katmanları) ---

	namespace Layers {
		constexpr JPH::ObjectLayer NonMoving = 0;
		constexpr JPH::ObjectLayer Moving = 1;
	}
	namespace BroadPhaseLayers {
		constexpr JPH::BroadPhaseLayer NonMoving(0);
		constexpr JPH::BroadPhaseLayer Moving(1);
	}

	class BroadPhaseLayerMap final : public JPH::BroadPhaseLayerInterface {
	public:
		JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
		JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
			return layer == Layers::NonMoving ? BroadPhaseLayers::NonMoving : BroadPhaseLayers::Moving;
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
			return layer == Layers::NonMoving ? broadPhase == BroadPhaseLayers::Moving : true;
		}
	};

	class ObjectPairFilter final : public JPH::ObjectLayerPairFilter {
	public:
		bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
			return a == Layers::Moving || b == Layers::Moving;
		}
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
	ObjectPairFilter objectPairs;
	JPH::TempAllocatorImpl temp{ 16 * 1024 * 1024 };
	JPH::PhysicsSystem system;
	bool broadPhaseOptimized = false;

	Impl(PhysicsWorld& world, Scene& target, const PhysicsSettings& physicsSettings) : owner(world), scene(target), settings(physicsSettings) {
		system.Init(65536, 0, 65536, 10240, broadPhaseLayers, objectVsBroadPhase, objectPairs);
		system.SetGravity(toJolt(settings.gravity));
		// Jolt'un varsayılanı 2 cm gömülmeye izin verir: küçük nesnelerde zemine batmış görünür. 5 mm (Unity ~1 cm).
		JPH::PhysicsSettings joltSettings = system.GetPhysicsSettings();
		joltSettings.mPenetrationSlop = 0.005f;
		system.SetPhysicsSettings(joltSettings);
		SceneHost::getRegistry(scene).on_destroy<PhysicsBodyState>().connect<&Impl::onStateDestroyed>(*this);
	}

	~Impl() {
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
	}

	void onStateDestroyed(entt::registry& registry, entt::entity entity) {
		const PhysicsBodyState& state = registry.get<PhysicsBodyState>(entity);
		JPH::BodyInterface& bodies = system.GetBodyInterface();
		bodies.RemoveBody(state.id);
		bodies.DestroyBody(state.id);
		if (RigidBody* rigidBody = registry.try_get<RigidBody>(entity))
			PhysicsWorld::setLink(*rigidBody, nullptr, UINT32_MAX);
	}

	static bool hasPhysics(const entt::registry& registry, entt::entity entity) {
		return registry.any_of<RigidBody, BoxCollider, SphereCollider, CapsuleCollider>(entity);
	}

	uint64_t computeKey(const entt::registry& registry, entt::entity entity, const Vector3& scale) const {
		KeyBuilder key;
		key.add(scale);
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
		return key.hash;
	}

	// Nesnenin collider'larından şekil (dünya ölçeğiyle). Collider yoksa boş şekil.
	JPH::RefConst<JPH::Shape> buildShape(const entt::registry& registry, entt::entity entity, const Vector3& scale, bool& sensor) const {
		struct Part {
			JPH::Ref<JPH::ShapeSettings> settings;
			Vector3 offset;
		};
		std::vector<Part> parts;
		bool allTriggers = true;
		const Vector3 absScale(std::abs(scale.x), std::abs(scale.y), std::abs(scale.z));
		const auto offsetOf = [&](const Vector3& center) { return Vector3(center.x * scale.x, center.y * scale.y, center.z * scale.z); };
		if (const BoxCollider* box = registry.try_get<BoxCollider>(entity)) {
			const Vector3 half(std::max(std::abs(box->size.x) * absScale.x * 0.5f, 0.005f), std::max(std::abs(box->size.y) * absScale.y * 0.5f, 0.005f),
				std::max(std::abs(box->size.z) * absScale.z * 0.5f, 0.005f));
			const float convexRadius = std::min(JPH::cDefaultConvexRadius, std::min({ half.x, half.y, half.z }) * 0.5f);
			parts.push_back({ new JPH::BoxShapeSettings(toJolt(half), convexRadius), offsetOf(box->center) });
			allTriggers &= box->isTrigger;
		}
		if (const SphereCollider* sphere = registry.try_get<SphereCollider>(entity)) {
			parts.push_back({ new JPH::SphereShapeSettings(std::max(sphere->radius * maxAbs(scale), 0.005f)), offsetOf(sphere->center) });
			allTriggers &= sphere->isTrigger;
		}
		if (const CapsuleCollider* capsule = registry.try_get<CapsuleCollider>(entity)) {
			const float radius = std::max(capsule->radius * std::max(absScale.x, absScale.z), 0.005f);
			const float halfCylinder = std::max(capsule->height * absScale.y * 0.5f - radius, 0.001f);
			parts.push_back({ new JPH::CapsuleShapeSettings(halfCylinder, radius), offsetOf(capsule->center) });
			allTriggers &= capsule->isTrigger;
		}
		sensor = !parts.empty() && allTriggers;

		JPH::Ref<JPH::ShapeSettings> shapeSettings;
		if (parts.empty()) {
			shapeSettings = new JPH::EmptyShapeSettings();
		}
		else if (parts.size() == 1) {
			shapeSettings = parts[0].offset == Vector3::zero ? parts[0].settings
				: JPH::Ref<JPH::ShapeSettings>(new JPH::RotatedTranslatedShapeSettings(toJolt(parts[0].offset), JPH::Quat::sIdentity(), parts[0].settings));
		}
		else {
			auto* compound = new JPH::StaticCompoundShapeSettings();
			for (const Part& part : parts)
				compound->AddShape(toJolt(part.offset), JPH::Quat::sIdentity(), part.settings);
			shapeSettings = compound;
		}
		const JPH::ShapeSettings::ShapeResult result = shapeSettings->Create();
		if (result.HasError()) {
			CATALYST_CORE_WARN("Fizik: '{0}' için şekil oluşturulamadı: {1}", SceneHost::makeEntity(scene, entity).getName(), result.GetError().c_str());
			return nullptr;
		}
		return result.Get();
	}

	void createBody(entt::registry& registry, entt::entity entity, uint64_t key, const Vector3* keepVelocity, const Vector3* keepAngular) {
		const Entity handle = SceneHost::makeEntity(scene, entity);
		const Transform& transform = handle.getTransform();
		const Vector3 scale = transform.getWorldScale();
		bool sensor = false;
		const JPH::RefConst<JPH::Shape> shape = buildShape(registry, entity, scale, sensor);
		if (!shape)
			return;
		RigidBody* rigidBody = registry.try_get<RigidBody>(entity);
		const BodyType type = rigidBody ? rigidBody->type : BodyType::Static;
		const JPH::EMotionType motion = type == BodyType::Dynamic ? JPH::EMotionType::Dynamic
			: type == BodyType::Kinematic ? JPH::EMotionType::Kinematic : JPH::EMotionType::Static;
		const Vector3 position = transform.getWorldPosition();
		const Quaternion rotation = transform.getWorldRotation();

		JPH::BodyCreationSettings body(shape, toJolt(position), toJolt(rotation), motion,
			motion == JPH::EMotionType::Static ? Layers::NonMoving : Layers::Moving);
		body.mUserData = static_cast<uint64_t>(static_cast<uint32_t>(entity));
		body.mIsSensor = sensor;
		body.mCollideKinematicVsNonDynamic = sensor;	// kinematik trigger statikleri de görsün (9.1b olayları)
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
		}
		else {
			body.mFriction = 0.5f;
		}
		JPH::BodyInterface& bodies = system.GetBodyInterface();
		const JPH::BodyID id = bodies.CreateAndAddBody(body, motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
		if (id.IsInvalid()) {
			CATALYST_CORE_ERROR("Fizik: '{0}' için gövde oluşturulamadı (gövde sınırı?).", handle.getName());
			return;
		}
		broadPhaseOptimized = false;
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
	}
};

PhysicsWorld::PhysicsWorld(Scene& scene, const PhysicsSettings& settings) : m_impl(std::make_unique<Impl>(*this, scene, settings)) {}

PhysicsWorld::~PhysicsWorld() = default;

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
	std::sort(candidates.begin(), candidates.end());
	candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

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
