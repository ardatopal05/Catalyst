#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Core/Log/EngineLog.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"

using namespace Catalyst;

// Motor bir DLL (roadmap 8.1); bu test programı onu dışarıdan kullanan bir modül (GameModule gibi). Kayıt defterleri ve
// sahne verisi tek kopya olmalı ve şablonlar (EnTT) iki tarafta aynı tipleri aynı kimlikle görmeli.

namespace DllBoundaryTestTypes {
	struct Payload {
		float value = 0.0f;
	};
	class Probe : public Behaviour {
	public:
		int hits = 0;
	};
}

using namespace DllBoundaryTestTypes;

TEST_SUITE("DllBoundary") {
	TEST_CASE("bu modülde yapılan kayıtlar motorun kayıt defterinde görünür (tek kopya)") {
		Reflection::reflect<Payload>("DllBoundary.Payload", Reflection::TypeKind::Struct).field("value", &Payload::value);
		const Reflection::TypeInfo* type = Reflection::findType("DllBoundary.Payload");	// motorun içinde arar
		REQUIRE(type != nullptr);
		CHECK(type->fields.size() == 1);

		// Behaviour tipi: bu modüldeki şablon kaydeder, motorun bileşen kayıt defteri bulur.
		const Detail::BehaviourType& probe = Detail::behaviourTypeOf<Probe>();
		CHECK(ComponentRegistry::findBehaviourType(probe.name) == &probe);
	}

	TEST_CASE("Time: oyun kodu motorun saatini okur") {
		// Motor her frame günceller (Application); burada yalnızca okumanın derlenip motordan geldiği.
		CHECK(Time::getDeltaTime().getSeconds() >= 0.0f);
		CHECK(Time::getElapsedTime() >= 0.0);
		CHECK(Time::getFrameCount() == Time::getFrameCount());
	}

	TEST_CASE("log tamponu tek kopya: bu modülün log çağrısı motorun tamponunda") {
		// Test programı log'u kendisi kurmaz; burada geçici klasöre kurulur ve test sonunda kapatılır.
		const bool ownsLog = !Log::isInitialized();
		if (ownsLog)
			Log::init(std::filesystem::temp_directory_path() / "CatalystDllBoundaryTests.log");
		const uint64_t before = Log::getBuffer().getLastSequence();
		CATALYST_CORE_INFO("DLL sınırı testi: {0}", 42);
#ifdef CATALYST_DIST
		// Dist'te log kapalı (CATALYST_LOG_CALL derlenir ama çalışmaz): tampona bir şey düşmez.
		CHECK(Log::getBuffer().getLastSequence() == before);
#else
		CHECK(Log::getBuffer().getLastSequence() > before);
#endif
		if (ownsLog)
			Log::shutdown();
	}

	TEST_CASE("EnTT: bu modülün şablonları motorun bileşenlerini aynı tip kimliğiyle görür (iki yönde)") {
		Scene scene("DLL");
		const Entity entity = scene.createEntity("Kutu");
		entity.addComponent<MeshRenderer>();	// motorun içinde (Entity::addBuiltin)
		entt::registry& registry = SceneHost::getRegistry(scene);
		const entt::entity handle = SceneHost::getHandle(entity);
		// Motorun eklediği bileşen bu modülde instantiate edilen şablonla bulunur.
		CHECK(registry.all_of<MeshRenderer>(handle));
		CHECK(registry.all_of<NameComponent>(handle));
		CHECK(registry.get<NameComponent>(handle).name == "Kutu");

		// Bu modülde eklenen bileşeni motor görür.
		registry.emplace<Light>(handle).intensity = 3.5f;
		REQUIRE(entity.getComponent<Light>() != nullptr);	// motorun içinde (Entity::getBuiltin)
		CHECK(entity.getComponent<Light>()->intensity == 3.5f);
		CHECK(scene.findEntitiesWith<Light>().size() == 1);	// motorun view'ı
		// Görünüm (view) bu modülde de aynı sonucu verir.
		size_t count = 0;
		for (const auto candidate : registry.view<const Light, const MeshRenderer>())
			count += candidate == handle ? 1 : 0;
		CHECK(count == 1);
	}
}
