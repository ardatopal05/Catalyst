#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst::Editor {
	// Projenin oyun kodu (GameModule, roadmap 8.2): nerede olduğu, nereye derlendiği.
	//
	//   <proje>/Assets/...              script'ler (.h, .cpp); proje ayarında başka bir klasör de verilebilir
	//   <proje>/Library/ScriptBuild/    editörün ürettiği GameModule.vcxproj (+ .filters) ve <Proje>.sln,
	//                                   bin/<konfigürasyon>/GameModule.dll, obj/, Loaded/ (yüklenen kopyalar)
	//
	// Proje dosyaları Library'de: git'e girmez, makineye özeldir (motorun yolu), silinirse yeniden üretilir. Unity'nin
	// .csproj/.sln üretmesinin karşılığı; kullanıcı elle düzenlemez.
	struct ScriptProjectPaths {
		std::filesystem::path engineRoot;		// motorun kökü: engine/include, build/, bin/<konfigürasyon>/
		std::filesystem::path projectRoot;
		std::filesystem::path scriptsDirectory;
		std::filesystem::path buildDirectory;	// <proje>/Library/ScriptBuild
		std::string configuration;				// editörünkiyle aynı (Debug / Release / Dist): aynı CRT ve STL
		std::string projectName;

		std::filesystem::path getProjectFile() const { return buildDirectory / "GameModule.vcxproj"; }
		std::filesystem::path getSolutionFile() const;
		// Editörün derlediği modül ve Visual Studio'nun içinden derlenen (ayrı klasörde: iki derleme aynı anda çalışabilir).
		std::filesystem::path getOutputLibrary() const { return buildDirectory / "bin" / configuration / "GameModule.dll"; }
		std::filesystem::path getVisualStudioOutputLibrary() const { return buildDirectory / "bin" / (configuration + "-VS") / "GameModule.dll"; }
		std::filesystem::path getShadowDirectory() const { return buildDirectory / "Loaded"; }
	};

	namespace ScriptProject {
		// Derlenen dosya mı (.h, .hpp, .inl, .cpp)?
		bool isScriptFile(const std::filesystem::path& path);
		// Klasördeki (alt klasörleriyle) script dosyaları, sıralı.
		std::vector<std::filesystem::path> collectScripts(const std::filesystem::path& directory);

		// GameModule.vcxproj, .filters ve .sln'i yazar. İçeriği değişmeyen dosyaya dokunmaz (Visual Studio "proje dışarıda
		// değişti" demesin, derleme gereksiz yere tekrarlanmasın). Bir dosya değiştiyse changed true olur.
		bool generate(const ScriptProjectPaths& paths, const std::vector<std::filesystem::path>& scripts, bool* changed = nullptr,
			std::string* error = nullptr);

		// Dosya adından C++ sınıf adı: harf, rakam ve '_' kalır; rakamla başlarsa '_' eklenir. Boşsa "YeniScript".
		std::string makeClassName(std::string_view fileStem);
		// "Oluştur > Script": tek dosyalık Behaviour (Unity'deki yeni script gibi).
		std::string makeBehaviourTemplate(std::string_view className);
	}
}
