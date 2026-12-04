#pragma once
#include <filesystem>

namespace Catalyst::Editor {
	// Editörün okuduğu motor klasörleri. Hepsi motorun kökünden: geliştirmede repo, dağıtılan editörde paketin kendisi
	// (tools/Package/package-editor.ps1 aynı düzeni kurar: <kök>/bin/<konfigürasyon>/editor/CatalystEditor.exe).
	//   editor/resources   editörün yazı tipleri ve ikonları
	//   templates          yeni proje şablonları
	//   engine/include, build/, bin/<konfigürasyon>/   script'lerin (GameModule) derlenmesi
	struct EditorPaths {
		// Kök, exe'nin bulunduğu klasörden yukarı doğru aranır (editor/resources ve engine/include olan ilk klasör); bulunamazsa
		// derleme sırasında gömülen yol. Böylece editör klasörüyle birlikte başka bir yere ya da bilgisayara taşınabilir.
		static const std::filesystem::path& getEngineRoot();
		static std::filesystem::path getResourcesDirectory() { return getEngineRoot() / "editor" / "resources"; }
		static std::filesystem::path getTemplatesDirectory() { return getEngineRoot() / "templates"; }
	};
}
