#include <doctest/doctest.h>
#include "Catalyst/Reflection.h"
#include "Catalyst/Script.h"
#include "Platform/ChildProcess.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/SceneHost.h"
#include "EditorInstance.h"
#include "Scripting/ExternalEditor.h"
#include "Scripting/ScriptBuilder.h"
#include "Scripting/ScriptProject.h"
#include "Scripting/ScriptRegistry.h"
#include "Serialization/SceneSerializer.h"

#include <filesystem>
#include <fstream>
#include <iterator>

#ifndef WIN32_LEAN_AND_MEAN
	#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
	#define NOMINMAX
#endif
#include <windows.h>

using namespace Catalyst;
using namespace Catalyst::Editor;

// Oyun kodu (roadmap Faz 8): modülün kayıtları, hot reload'da Behaviour'ların taşınması, derleyici çıktısı, üretilen
// proje dosyaları. Gerçek bir GameModule'ün derlenip yüklenmesi editörün self-test'inde (--self-test=workflow).

namespace ScriptingTestTypes {
	enum class Mood : int32_t { Calm, Angry };

	struct Payload {
		int value = 0;
	};

	class Ephemeral : public Behaviour {
	public:
		float value = 1.0f;
	};

	// Hot reload: modülün tipi. Sürüm 1'de speed + legacy kayıtlı, sürüm 2'de speed + turns (legacy silindi, turns yeni).
	class Spin : public Behaviour {
	public:
		float speed = 1.0f;
		int legacy = 0;
		int turns = 4;
	};

	// Uygulamanın kendi tipi (modülün değil): aynı entity'de, sırası korunmalı.
	class Blink : public Behaviour {
	public:
		float rate = 2.0f;
	};
}

using namespace ScriptingTestTypes;

namespace {
	std::string readAll(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}

	struct TempDirectory {
		std::filesystem::path path;
		explicit TempDirectory(const char* name) : path(std::filesystem::temp_directory_path() / name) {
			std::error_code ec;
			std::filesystem::remove_all(path, ec);
			std::filesystem::create_directories(path, ec);
		}
		~TempDirectory() {
			std::error_code ec;
			std::filesystem::remove_all(path, ec);
		}
	};
}

TEST_SUITE("Scripting") {
	TEST_CASE("modül yüklenirken yapılan kayıtlar modüle ait, boşaltılınca hepsi silinir") {
		const Scripting::ModuleId id = Scripting::allocateModuleId();
		{
			Scripting::ModuleRegistrationScope scope(id);
			CHECK(Scripting::getRegisteringModule() == id);
			Reflection::reflect<Payload>("ScriptingTests.Payload", Reflection::TypeKind::Struct).field("value", &Payload::value);
			Reflection::reflectEnum<Mood>({ { "Calm", Mood::Calm }, { "Angry", Mood::Angry } });
			Reflection::reflectBehaviour<Ephemeral>().field("value", &Ephemeral::value);
		}
		CHECK(Scripting::getRegisteringModule() == 0);
		const Catalyst::Detail::BehaviourType* type = ComponentRegistry::findBehaviourType("ScriptingTestTypes::Ephemeral");
		REQUIRE(type != nullptr);
		CHECK(ComponentRegistry::getBehaviourTypeOwner(*type) == id);
		CHECK(Reflection::findType("ScriptingTests.Payload") != nullptr);
		CHECK(Reflection::findEnum(Reflection::getEnumName<Mood>()) != nullptr);

		CHECK(Scripting::unregisterModule(id) == 4);	// Behaviour tipi, iki reflection tipi, enum
		CHECK(ComponentRegistry::findBehaviourType("ScriptingTestTypes::Ephemeral") == nullptr);
		CHECK(Reflection::findType("ScriptingTestTypes::Ephemeral") == nullptr);
		CHECK(Reflection::findType("ScriptingTests.Payload") == nullptr);
		CHECK(Reflection::findEnum(Reflection::getEnumName<Mood>()) == nullptr);
		CHECK(Scripting::unregisterModule(0) == 0);	// uygulamanın kayıtları hiç silinmez
	}

	TEST_CASE("modül motorun tiplerini ezemez") {
		const Reflection::TypeInfo* light = Reflection::findType("Light");
		REQUIRE(light != nullptr);
		const size_t fields = light->fields.size();
		const Scripting::ModuleId id = Scripting::allocateModuleId();
		{
			Scripting::ModuleRegistrationScope scope(id);
			Reflection::reflect<Payload>("Light", Reflection::TypeKind::Behaviour).field("value", &Payload::value);
		}
		light = Reflection::findType("Light");
		REQUIRE(light != nullptr);
		CHECK(light->kind == Reflection::TypeKind::Component);
		CHECK(light->fields.size() == fields);
		CHECK(Scripting::unregisterModule(id) == 0);
		CHECK(Reflection::findType("Light") != nullptr);
	}

	TEST_CASE("hot reload: Behaviour'lar veriye çevrilir, yeni sürümle sırası ve değerleriyle geri gelir") {
		const Scripting::ModuleId version1 = Scripting::allocateModuleId();
		{
			Scripting::ModuleRegistrationScope scope(version1);
			Reflection::reflectBehaviour<Spin>().field("speed", &Spin::speed).field("legacy", &Spin::legacy);
		}
		Reflection::reflectBehaviour<Blink>().field("rate", &Blink::rate);
		const auto ownedBy = [](Scripting::ModuleId id) {
			return [id](const Catalyst::Detail::BehaviourType& type) { return ComponentRegistry::getBehaviourTypeOwner(type) == id; };
		};

		Scene scene("Reload");
		const Entity entity = scene.createEntity("Nesne");
		const Entity other = scene.createEntity("Yalnızca uygulamanın script'i");
		Spin& first = entity.addComponent<Spin>();
		first.speed = 7.0f;
		first.legacy = 5;
		entity.addComponent<Blink>().rate = 9.0f;
		entity.addComponent<Spin>().speed = 3.0f;
		other.addComponent<Blink>().rate = 4.0f;
		const std::string before = SceneSerializer::serialize(scene);

		// 1) Modül boşaltılmadan önce: modülün Behaviour'u olan entity'nin bütün Behaviour'ları veriye çevrilir.
		CHECK(SceneSerializer::detachBehaviours(scene, ownedBy(version1)) == 1);
		CHECK(SceneHost::getBehaviourCount(entity) == 0);
		CHECK(SceneHost::getBehaviourCount(other) == 1);	// modülün script'i yok: dokunulmaz
		CHECK(SceneSerializer::serialize(scene) == before);	// veri olarak da dosyaya aynı yazılır
		CHECK(Scripting::unregisterModule(version1) == 2);
		CHECK(SceneSerializer::serialize(scene) == before);	// modül yokken de veri korunur

		// 2) Yeni sürüm: legacy silindi, turns eklendi. (Gerçekte yeni DLL'in kendi statikleri kaydeder; burada aynı tip
		// nesnesi yeniden kaydedilir.)
		const Scripting::ModuleId version2 = Scripting::allocateModuleId();
		{
			Scripting::ModuleRegistrationScope scope(version2);
			Catalyst::Detail::registerBehaviourType(Catalyst::Detail::behaviourTypeOf<Spin>());
			Reflection::reflectBehaviour<Spin>().field("speed", &Spin::speed).field("turns", &Spin::turns);
		}
		CHECK(SceneSerializer::resolveBehaviours(scene) == 3);
		REQUIRE(SceneHost::getBehaviourCount(entity) == 3);
		const auto* spin = dynamic_cast<const Spin*>(SceneHost::getBehaviour(entity, 0));
		const auto* blink = dynamic_cast<const Blink*>(SceneHost::getBehaviour(entity, 1));
		const auto* last = dynamic_cast<const Spin*>(SceneHost::getBehaviour(entity, 2));
		REQUIRE((spin && blink && last));
		CHECK(spin->speed == 7.0f);
		CHECK(spin->legacy == 0);	// artık kayıtlı değil: varsayılan
		CHECK(spin->turns == 4);	// yeni alan: varsayılan
		CHECK(blink->rate == 9.0f);
		CHECK(last->speed == 3.0f);
		CHECK(dynamic_cast<const Blink*>(SceneHost::getBehaviour(other, 0))->rate == 4.0f);
		CHECK_FALSE(SceneHost::getRegistry(scene).all_of<UnresolvedDataComponent>(SceneHost::getHandle(entity)));

		// Temizlik: Spin'in örnekleri modül kaydından önce yok edilir (gerçekte DLL boşaltılmadan önce).
		SceneSerializer::detachBehaviours(scene, ownedBy(version2));
		Scripting::unregisterModule(version2);
	}

	TEST_CASE("derleyici çıktısından hatalar ve uyarılar") {
		const std::string output =
			"  Script'ler derleniyor\n"
			"C:\\Oyun\\Assets\\Scripts\\Player.h(12,9): error C2065: 'hiz': bildirimi yapılmamış tanımlayıcı [C:\\Oyun\\Library\\ScriptBuild\\GameModule.vcxproj]\r\n"
			"C:\\Oyun\\Assets\\Scripts\\Player.h(12,9): error C2065: 'hiz': bildirimi yapılmamış tanımlayıcı [C:\\Oyun\\Library\\ScriptBuild\\GameModule.vcxproj]\n"
			"C:\\Oyun\\Assets\\Scripts\\Enemy.h(3): warning CHT100: 'Enemy::path' (std::map<int,int>) kaydedilemiyor\n"
			"GameModule.obj : error LNK2019: çözümlenmemiş dış sembol \"void __cdecl f(void)\" [C:\\Oyun\\Library\\ScriptBuild\\GameModule.vcxproj]\n"
			"LINK : fatal error LNK1104: 'GameModule.dll' dosyası açılamıyor\n"
			"  GameModule.vcxproj -> C:\\Oyun\\Library\\ScriptBuild\\bin\\Debug\\GameModule.dll\n";
		const std::vector<ScriptDiagnostic> diagnostics = ScriptBuilder::parseOutput(output);
		REQUIRE(diagnostics.size() == 4);	// yinelenen bir kez
		CHECK(diagnostics[0].severity == ScriptDiagnostic::Severity::Error);
		CHECK(diagnostics[0].file == std::filesystem::path("C:\\Oyun\\Assets\\Scripts\\Player.h"));
		CHECK(diagnostics[0].line == 12);
		CHECK(diagnostics[0].column == 9);
		CHECK(diagnostics[0].code == "C2065");
		CHECK(diagnostics[0].message == "'hiz': bildirimi yapılmamış tanımlayıcı");
		CHECK(diagnostics[1].severity == ScriptDiagnostic::Severity::Warning);
		CHECK(diagnostics[1].line == 3);
		CHECK(diagnostics[1].column == 0);
		CHECK(diagnostics[1].code == "CHT100");
		CHECK(diagnostics[2].file.empty());
		CHECK(diagnostics[2].code == "LNK2019");
		CHECK(diagnostics[2].message.ends_with("(void)\""));
		CHECK(diagnostics[3].code == "LNK1104");
		CHECK(diagnostics[3].severity == ScriptDiagnostic::Severity::Error);
	}

	TEST_CASE("GameModule proje dosyaları: script'ler, motorun yolu, klasörler; değişmeyen dosyaya dokunulmaz") {
		TempDirectory temp("CatalystScriptProjectTest");
		const std::filesystem::path assets = temp.path / "Assets";
		const std::filesystem::path enemies = assets / "Scripts" / std::filesystem::path(u8"Düşmanlar");
		std::filesystem::create_directories(enemies);
		std::ofstream(assets / "Scripts" / "Player.h") << "#pragma once\n";
		std::ofstream(enemies / "Enemy.h") << "#pragma once\n";
		std::ofstream(assets / "Scripts" / "Util.cpp") << "\n";
		std::ofstream(assets / "Scripts" / "Notlar.txt") << "script değil\n";

		ScriptProjectPaths paths;
		paths.engineRoot = "C:\\Motor";
		paths.projectRoot = temp.path;
		paths.scriptsDirectory = assets;
		paths.buildDirectory = temp.path / "Library" / "ScriptBuild";
		paths.configuration = "Debug";
		paths.projectName = "Oyunum";
		const std::vector<std::filesystem::path> scripts = ScriptProject::collectScripts(assets);
		CHECK(scripts.size() == 3);

		bool changed = false;
		REQUIRE(ScriptProject::generate(paths, scripts, &changed));
		CHECK(changed);
		const std::string project = readAll(paths.getProjectFile());
		CHECK(project.find("<CatalystRoot>C:\\Motor\\</CatalystRoot>") != std::string::npos);
		CHECK(project.find("Catalyst.GameModule.props") != std::string::npos);
		CHECK(project.find("<ClInclude Include=\"..\\..\\Assets\\Scripts\\Player.h\" />") != std::string::npos);
		CHECK(project.find("<ClInclude Include=\"..\\..\\Assets\\Scripts\\Düşmanlar\\Enemy.h\" />") != std::string::npos);
		CHECK(project.find("<ClCompile Include=\"..\\..\\Assets\\Scripts\\Util.cpp\" />") != std::string::npos);
		CHECK(project.find("Notlar") == std::string::npos);
		const std::string filters = readAll(std::filesystem::path(paths.getProjectFile()) += ".filters");
		CHECK(filters.find("<Filter Include=\"Scripts\\Düşmanlar\">") != std::string::npos);
		const std::string solution = readAll(paths.getSolutionFile());
		CHECK(solution.find("\"GameModule\", \"GameModule.vcxproj\"") != std::string::npos);
		CHECK(paths.getSolutionFile().filename() == "Oyunum.sln");
		// F5: editörü bu projeyle başlatır (her konfigürasyon kendi editörünü).
		const std::string user = readAll(std::filesystem::path(paths.getProjectFile()) += ".user");
		CHECK(user.find("<LocalDebuggerCommand>C:\\Motor\\bin\\Debug\\editor\\CatalystEditor.exe</LocalDebuggerCommand>") != std::string::npos);
		CHECK(user.find("C:\\Motor\\bin\\Release\\editor\\CatalystEditor.exe") != std::string::npos);
		CHECK(user.find("--project &quot;") != std::string::npos);

		// Aynı girdiyle ikinci kez: hiçbir dosya yeniden yazılmaz. Yeni script: proje değişir.
		REQUIRE(ScriptProject::generate(paths, scripts, &changed));
		CHECK_FALSE(changed);
		std::ofstream(assets / "Scripts" / "Camera2.h") << "#pragma once\n";
		REQUIRE(ScriptProject::generate(paths, ScriptProject::collectScripts(assets), &changed));
		CHECK(changed);
	}

	TEST_CASE("Konsol mesajındaki kaynak konumu (çift tıkla kodda açma)") {
		const std::filesystem::path base = "C:\\Oyun";
		const auto relative = ExternalEditor::parseLocation("Assets\\Scripts\\Player.h(12,9): error C2065: 'hiz': tanımsız", base);
		REQUIRE(relative.has_value());
		CHECK(relative->file == std::filesystem::path("C:\\Oyun\\Assets\\Scripts\\Player.h"));
		CHECK(relative->line == 12);
		CHECK(relative->column == 9);
		const auto absolute = ExternalEditor::parseLocation("D:\\Başka\\Enemy.h(3): warning CHT100: kaydedilemiyor", base);
		REQUIRE(absolute.has_value());
		CHECK(absolute->file == std::filesystem::path(u8"D:\\Başka\\Enemy.h"));
		CHECK(absolute->line == 3);
		CHECK(absolute->column == 0);
		CHECK_FALSE(ExternalEditor::parseLocation("Script'ler derlendi (2.4 sn).", base).has_value());
		CHECK_FALSE(ExternalEditor::parseLocation("Proje açıldı: Oyun (C:\\Oyun)", base).has_value());
		CHECK_FALSE(ExternalEditor::parseLocation("error LNK2019: çözümlenmemiş dış sembol", base).has_value());

		CHECK(ExternalEditor::fromString(ExternalEditor::toString(ExternalEditorKind::VisualStudioCode)) == ExternalEditorKind::VisualStudioCode);
		CHECK_FALSE(ExternalEditor::fromString("Notepad").has_value());
	}

	TEST_CASE("Visual Studio'da F5: projeyle açık editör bulunur ve ona oynat isteği gider") {
		TempDirectory temp("CatalystEditorInstanceTest");
		CHECK(EditorInstance::findRunning(temp.path) == 0);	// açık editör yok
		CHECK_FALSE(EditorInstance::requestPlay(temp.path));
		{
			EditorInstance instance(temp.path);
			CHECK(EditorInstance::findRunning(temp.path) == static_cast<uint32_t>(GetCurrentProcessId()));
			CHECK(EditorInstance::findRunning(temp.path / "." ) != 0);	// aynı klasörün farklı yazımı
			CHECK(EditorInstance::findRunning(temp.path / "Baska") == 0);
			CHECK_FALSE(instance.takePlayRequest());
			CHECK(EditorInstance::requestPlay(temp.path));
			CHECK(instance.takePlayRequest());
			CHECK_FALSE(instance.takePlayRequest());	// istek başına bir kez
		}
		CHECK(EditorInstance::findRunning(temp.path) == 0);	// editör kapanınca adres kalkar
	}

	TEST_CASE("yeni script'in sınıf adı ve şablonu") {
		CHECK(ScriptProject::makeClassName("PlayerController") == "PlayerController");
		CHECK(ScriptProject::makeClassName("YeniScript 2") == "YeniScript2");
		CHECK(ScriptProject::makeClassName("3D Kamera") == "_3DKamera");
		CHECK(ScriptProject::makeClassName("şş") == "YeniScript");
		const std::string code = ScriptProject::makeBehaviourTemplate("Oyuncu");
		CHECK(code.find("#include <Catalyst/Script.h>") != std::string::npos);
		CHECK(code.find("class Oyuncu : public Behaviour {") != std::string::npos);
		CHECK(code.find("void onUpdate(Timestep ts) override") != std::string::npos);
	}

	TEST_CASE("alt süreç: çıktı ve çıkış kodu; argümanların tırnaklanması") {
		CHECK(ChildProcess::quoteArgument("basit") == "basit");
		CHECK(ChildProcess::quoteArgument("iki kelime") == "\"iki kelime\"");
		CHECK(ChildProcess::quoteArgument("C:\\Klasör\\") == "C:\\Klasör\\");
		CHECK(ChildProcess::quoteArgument("C:\\Boşluklu Klasör\\") == "\"C:\\Boşluklu Klasör\\\\\"");
		CHECK(ChildProcess::quoteArgument("a\"b") == "\"a\\\"b\"");
		CHECK(ChildProcess::quoteArgument("") == "\"\"");

		ChildProcess::Options options;
		options.executable = "C:\\Windows\\System32\\cmd.exe";
		options.arguments = { "/c", "echo merhaba&& exit 3" };
		options.environment = { { "CATALYST_TEST_VALUE", "deger" } };
		const std::optional<ChildProcess::Result> result = ChildProcess::run(options, std::chrono::seconds(20));
		REQUIRE(result.has_value());
		CHECK(result->exitCode == 3);
		CHECK(result->output.find("merhaba") != std::string::npos);

		options.arguments = { "/c", "echo %CATALYST_TEST_VALUE%" };
		const std::optional<ChildProcess::Result> environment = ChildProcess::run(options, std::chrono::seconds(20));
		REQUIRE(environment.has_value());
		CHECK(environment->output.find("deger") != std::string::npos);
	}
}
