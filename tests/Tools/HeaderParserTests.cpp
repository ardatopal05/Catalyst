#include <doctest/doctest.h>
#include "HeaderTool/HeaderParser.h"

#include <algorithm>

using namespace Catalyst::HeaderTool;

// CatalystHeaderTool: script başlıklarından alanların otomatik kaydı (roadmap 6.1).

namespace {
	const ParsedClass* findClass(const ParseResult& result, std::string_view name) {
		const auto it = std::find_if(result.classes.begin(), result.classes.end(), [&](const ParsedClass& c) { return c.name == name; });
		return it != result.classes.end() ? &*it : nullptr;
	}

	const char* Script = R"(#pragma once
#include <Catalyst/Script.h>
using namespace Catalyst;

namespace Oyun {
	enum class Mode { Idle, Chase = 3, Flee };

	// Yorumdaki "class Sahte : public Behaviour {" sayılmaz
	class Enemy : public Behaviour {
	public:
		virtual void attack() = 0;	// soyut: kaydedilmez, alanları türeyenlere geçer
		int health = 100;
	};

	class Guard final : public Enemy {
	public:
		CATALYST_RANGE(0, 720)
		CATALYST_TOOLTIP("Derece/" "saniye")
		float speed = 90.0f, turn{ 2.0f };
		Vector3 axis = Vector3::up;
		Mode mode = Mode::Chase;
		std::vector<Catalyst::Material> materials;
		CATALYST_HIDE_IN_INSPECTOR
		Entity target;
		CATALYST_NON_SERIALIZED
		float timer = 0.0f;
		Light* cachedLight = nullptr;	// kaydedilemez: uyarı
		static constexpr int Max = 3;	// static: atlanır
		const float fixed = 1.0f;		// const: atlanır

		void attack() override {}
		void onUpdate(Timestep ts) override {
			if (ts > 0.0f) { timer += ts; }
		}
	private:
		float m_secret = 1.0f;
	};
}

struct Helper {
	int value = 0;	// Behaviour değil: kaydedilmez
};
)";
}

TEST_SUITE("HeaderTool") {
	TEST_CASE("sınıflar, kalıtım, public alanlar ve özellikler") {
		const ParseResult result = parse(Script, "Guard.h");
		REQUIRE(result.enums.size() == 1);
		CHECK(result.enums[0].name == "Oyun::Mode");
		CHECK(result.enums[0].values == std::vector<std::string>{ "Idle", "Chase", "Flee" });

		const ParsedClass* enemy = findClass(result, "Oyun::Enemy");
		REQUIRE(enemy != nullptr);
		CHECK(enemy->isAbstract);
		CHECK(enemy->bases == std::vector<std::string>{ "Behaviour" });

		const ParsedClass* guard = findClass(result, "Oyun::Guard");
		REQUIRE(guard != nullptr);
		CHECK_FALSE(guard->isAbstract);
		CHECK(guard->bases == std::vector<std::string>{ "Enemy" });
		std::vector<std::string> names;
		for (const ParsedField& field : guard->fields)
			names.push_back(field.name);
		// timer NON_SERIALIZED, m_secret private, Max static, fixed const: yoklar.
		CHECK(names == std::vector<std::string>{ "speed", "turn", "axis", "mode", "materials", "target", "cachedLight" });
		CHECK(guard->fields[0].hasRange);
		CHECK(guard->fields[0].rangeMax == "720");
		CHECK(guard->fields[0].tooltip == "\"Derece/\" \"saniye\"");
		CHECK(guard->fields[1].hasRange);	// aynı bildirimdeki ikinci alan da özellikleri taşır
		CHECK(guard->fields[4].type == "std::vector<Material>");
		CHECK(guard->fields[5].hideInInspector);
		CHECK(guard->fields[6].type == "Light*");
		CHECK(findClass(result, "Helper") != nullptr);
	}

	TEST_CASE("kayıt kodu üretimi") {
		std::vector<Diagnostic> warnings;
		const std::string code = generate({ parse(Script, "Guard.h") }, { "Guard.h" }, warnings);
		CHECK(code.find("#include \"Guard.h\"") != std::string::npos);
		CHECK(code.find("reflectEnum<::Oyun::Mode>") != std::string::npos);
		CHECK(code.find("reflectBehaviour<::Oyun::Guard>()") != std::string::npos);
		CHECK(code.find("reflectBehaviour<::Oyun::Enemy>") == std::string::npos);	// soyut
		CHECK(code.find("reflectBehaviour<::Helper>") == std::string::npos);		// Behaviour değil
		CHECK(code.find(".field(\"health\", &::Oyun::Guard::health)") != std::string::npos);	// temel sınıftan
		CHECK(code.find(".field(\"speed\", &::Oyun::Guard::speed, { .rangeMin = static_cast<float>(0), .rangeMax = static_cast<float>(720), "
			".hasRange = true, .tooltip = \"Derece/\" \"saniye\" })") != std::string::npos);
		CHECK(code.find("cachedLight") == std::string::npos);
		REQUIRE(warnings.size() == 1);
		CHECK(warnings[0].message.find("cachedLight") != std::string::npos);
		CHECK(warnings[0].line > 0);
	}

	TEST_CASE("CATALYST_MIN: alt sınır (Unity: [Min])") {
		const char* script = R"(#include <Catalyst/Script.h>
using namespace Catalyst;
class Jumper : public Behaviour {
public:
	CATALYST_MIN(0)
	float height = 2.0f;
	CATALYST_MIN(0.5f) CATALYST_TOOLTIP("Saniye")
	float cooldown = 1.0f;
};
)";
		const ParseResult result = parse(script, "Jumper.h");
		const ParsedClass* jumper = findClass(result, "Jumper");
		REQUIRE(jumper != nullptr);
		REQUIRE(jumper->fields.size() == 2);
		CHECK(jumper->fields[0].hasMinimum);
		CHECK(jumper->fields[0].minimum == "0");
		CHECK_FALSE(jumper->fields[0].hasRange);
		CHECK(jumper->fields[1].minimum == "0.5f");
		std::vector<Diagnostic> warnings;
		const std::string code = generate({ result }, { "Jumper.h" }, warnings);
		CHECK(code.find(".field(\"height\", &::Jumper::height, { .minimum = static_cast<float>(0), .hasMinimum = true })") != std::string::npos);
		CHECK(code.find(".minimum = static_cast<float>(0.5f), .hasMinimum = true, .tooltip = \"Saniye\"") != std::string::npos);
	}

	TEST_CASE("oyun modülü için kayıt kodu: tek giriş noktası (roadmap 8.2)") {
		std::vector<Diagnostic> warnings;
		const std::string code = generate({ parse(Script, "Guard.h") }, { "Scripts/Guard.h" }, warnings, Output::Module);
		CHECK(code.find("#include \"Scripts/Guard.h\"") != std::string::npos);
		CHECK(code.find("extern \"C\" __declspec(dllexport) void catalystRegisterModule() {") != std::string::npos);
		CHECK(code.find("\treflectBehaviour<::Oyun::Guard>()") != std::string::npos);
		CHECK(code.find("\treflectEnum<::Oyun::Mode>") != std::string::npos);
		CHECK(code.find("s_scriptsRegistered") == std::string::npos);	// statik kurulum yok: motor çağırır
	}

	TEST_CASE("tip adlarının normalleştirilmesi") {
		CHECK(normalizeType("std :: vector < Catalyst :: Material >") == "std::vector<Material>");
		CHECK(normalizeType("::Catalyst::Vector3") == "Vector3");
		CHECK(normalizeType("unsigned   int") == "unsigned int");
	}
}
