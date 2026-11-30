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
		CHECK(light->findField("intensity")->attributes.hasMinimum);	// Unity'deki gibi: alt sınır 0, üst sınır yok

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

	TEST_CASE("sayı alanları sınırlarına çekilir: range, alt sınır, diziler") {
		struct Limits {
			float ratio = 0.5f;
			float distance = 1.0f;
			int32_t count = 1;
			uint32_t flags = 1;
			std::vector<float> weights;
			float free = 0.0f;
		};
		reflect<Limits>("ReflectionTests.Limits", TypeKind::Struct)
			.field("ratio", &Limits::ratio, { .rangeMin = 0.0f, .rangeMax = 1.0f, .hasRange = true })
			.field("distance", &Limits::distance, { .minimum = 0.25f, .hasMinimum = true })
			.field("count", &Limits::count, { .minimum = 1.0f, .hasMinimum = true })
			.field("flags", &Limits::flags, { .minimum = 2.0f, .hasMinimum = true })
			.field("weights", &Limits::weights, { .minimum = 0.0f, .hasMinimum = true })
			.field("free", &Limits::free);
		const TypeInfo* type = findType("ReflectionTests.Limits");
		REQUIRE(type != nullptr);
		Limits limits{ 3.0f, -4.0f, -2, 0, { 1.0f, -1.0f, 0.5f }, -9.0f };
		const auto clamp = [&](const char* name) { return clampToAttributes(*type->findField(name), type->findField(name)->getAddress(&limits)); };
		CHECK(clamp("ratio"));
		CHECK(limits.ratio == 1.0f);
		CHECK(clamp("distance"));
		CHECK(limits.distance == 0.25f);
		CHECK(clamp("count"));
		CHECK(limits.count == 1);
		CHECK(clamp("flags"));
		CHECK(limits.flags == 2u);
		CHECK(clamp("weights"));
		CHECK(limits.weights == std::vector<float>{ 1.0f, 0.0f, 0.5f });
		CHECK_FALSE(clamp("free"));		// sınırı yok
		CHECK(limits.free == -9.0f);
		CHECK_FALSE(clamp("ratio"));	// zaten sınırlar içinde

		// Motorun ışığı ve kamerası (roadmap: Inspector'da negatif menzil yapılabiliyordu).
		const TypeInfo* light = findType("Light");
		REQUIRE(light != nullptr);
		CHECK(light->findField("range")->attributes.hasMinimum);
		CHECK(light->findField("intensity")->attributes.hasMinimum);
		CHECK(light->findField("spotAngle")->attributes.hasRange);
		const TypeInfo* camera = findType("Camera");
		REQUIRE(camera != nullptr);
		for (const char* name : { "orthographicSize", "nearClip", "farClip" })
			CHECK(camera->findField(name)->attributes.minimum > 0.0f);
	}

	TEST_CASE("tip isimleri derleyici adından") {
		CHECK(makeTypeName("enum Catalyst::LightType") == "Catalyst::LightType");
		CHECK(makeTypeName("class Oyun::Kapi") == "Oyun::Kapi");
		CHECK(getEnumName<LightType>() == "Catalyst::LightType");
	}
}
