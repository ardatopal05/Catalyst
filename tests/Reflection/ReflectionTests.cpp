#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"

#include <vector>

using namespace Catalyst;
using namespace Catalyst::Reflection;

namespace {
	enum class Mood : uint8_t { Calm, Angry = 5 };

	class Patrol : public Behaviour {
	public:
		float speed = 3.0f;
		Mood mood = Mood::Calm;
		std::vector<Vector3> waypoints;
		Entity target;
		Material look;
		std::string label = "devriye";
	};

	struct Sidekick : Patrol {
		int lives = 3;
	};
}

TEST_SUITE("Reflection") {
	TEST_CASE("motorun bileşenleri kayıtlı") {
		const TypeInfo* transform = findType("Transform");
		REQUIRE(transform != nullptr);
		REQUIRE(transform->findField("position") != nullptr);
		CHECK(transform->findField("position")->kind == FieldKind::Vector3);
		CHECK(transform->findField("rotation")->kind == FieldKind::Quaternion);

		const TypeInfo* light = findType("Light");
		REQUIRE(light != nullptr);
		const FieldInfo* type = light->findField("type");
		REQUIRE(type != nullptr);
		CHECK(type->kind == FieldKind::Enum);
		const EnumInfo* lightType = findEnum(type->enumName);
		REQUIRE(lightType != nullptr);
		CHECK(lightType->find("Spot")->value == static_cast<int64_t>(LightType::Spot));
		CHECK(light->findField("intensity")->attributes.hasRange);

		const FieldInfo* materials = findType("MeshRenderer")->findField("materials");
		REQUIRE(materials != nullptr);
		CHECK(materials->kind == FieldKind::Array);
		CHECK(materials->elementKind == FieldKind::Material);
		CHECK(findType("Environment") != nullptr);
	}

	TEST_CASE("alanların yeri ve tipleri; diziler, enum'lar, referanslar") {
		reflectEnum<Mood>({ { "Calm", Mood::Calm }, { "Angry", Mood::Angry } });
		reflectBehaviour<Patrol>()
			.field("speed", &Patrol::speed, { .rangeMin = 0.0f, .rangeMax = 10.0f, .hasRange = true, .tooltip = "birim/saniye" })
			.field("mood", &Patrol::mood)
			.field("waypoints", &Patrol::waypoints)
			.field("target", &Patrol::target)
			.field("look", &Patrol::look)
			.field("label", &Patrol::label);

		const TypeInfo* type = findType(Catalyst::Detail::behaviourTypeOf<Patrol>().name);
		REQUIRE(type != nullptr);
		CHECK(type->kind == TypeKind::Behaviour);
		REQUIRE(type->fields.size() == 6);
		CHECK(type->fields[0].attributes.tooltip == "birim/saniye");
		CHECK(type->fields[1].kind == FieldKind::Enum);
		CHECK(type->fields[1].size == 1);
		CHECK(findEnum(type->fields[1].enumName)->find(int64_t{ 5 })->name == "Angry");

		// Alan adresleri Behaviour alt nesnesine göre: motor script'lere Behaviour* üzerinden erişir.
		Patrol patrol;
		patrol.speed = 7.5f;
		patrol.waypoints = { Vector3::up, Vector3::right };
		Behaviour* base = &patrol;
		CHECK(*static_cast<float*>(type->fields[0].getAddress(base)) == 7.5f);
		const FieldInfo& waypoints = type->fields[2];
		CHECK(waypoints.kind == FieldKind::Array);
		CHECK(waypoints.elementKind == FieldKind::Vector3);
		void* array = waypoints.getAddress(base);
		CHECK(waypoints.array.getSize(array) == 2);
		CHECK(*static_cast<Vector3*>(waypoints.array.getElement(array, 1)) == Vector3::right);
		waypoints.array.resize(array, 3);
		CHECK(patrol.waypoints.size() == 3);
		CHECK(type->fields[3].kind == FieldKind::Entity);
		CHECK(type->fields[4].kind == FieldKind::Material);
		CHECK(type->fields[5].kind == FieldKind::String);
	}

	TEST_CASE("türeyen script temel sınıfın alanlarını da kaydedebilir") {
		reflectBehaviour<Sidekick>()
			.field("speed", &Sidekick::speed)
			.field("lives", &Sidekick::lives);
		const TypeInfo* type = findType(Catalyst::Detail::behaviourTypeOf<Sidekick>().name);
		REQUIRE(type != nullptr);
		Sidekick sidekick;
		sidekick.speed = 2.0f;
		sidekick.lives = 9;
		Behaviour* base = &sidekick;
		CHECK(*static_cast<float*>(type->findField("speed")->getAddress(base)) == 2.0f);
		CHECK(*static_cast<int32_t*>(type->findField("lives")->getAddress(base)) == 9);
	}

	TEST_CASE("tip isimleri derleyici adından") {
		CHECK(makeTypeName("enum Catalyst::LightType") == "Catalyst::LightType");
		CHECK(makeTypeName("class Oyun::Kapi") == "Oyun::Kapi");
		CHECK(getEnumName<LightType>() == "Catalyst::LightType");
	}
}
