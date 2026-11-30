#pragma once
#include "Scripting/ScriptBuilder.h"
#include "Scripting/ScriptProject.h"

#include "Platform/FileWatcher.h"
#include "Scripting/ScriptModule.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst {
	class Project;
	class Scene;
}

namespace Catalyst::Editor {
	// Projenin oyun kodu, editörde (roadmap 8.2, 8.3). Unity'deki gibi kullanıcı yalnızca script'ini kaydeder:
	//
	//   script değişti (dosya izleyicisi) -> proje dosyaları (gerekirse) yeniden üretilir -> MSBuild arka planda derler
	//   -> hatalar/uyarılar Console'a -> başarılıysa: sahnedeki modül Behaviour'ları veriye çevrilir, eski modül
	//   boşaltılır, yenisi yüklenir, Behaviour'lar verisiyle yeniden oluşturulur (Inspector'daki değerler korunur).
	//
	// Yeniden yükleme yalnızca Edit modunda; Play sırasında biten bir derleme Stop'a kadar bekler. Derleme başarısızsa eski
	// modül yüklü kalır. Visual Studio'dan derlenen modül de (DLL değişince) aynı şekilde yüklenir.
	class ScriptingSystem {
	public:
		// Editörün köşesinde kısa süre görünen not (kaydedildi, derlendi, başarısız).
		struct Notification {
			enum class Kind : uint8_t { Info, Success, Error };
			Kind kind = Kind::Info;
			std::string text;
		};

		enum class Status : uint8_t {
			NoScripts,		// projede script yok
			Ready,			// modül güncel ve yüklü
			Compiling,
			Failed,			// son derleme ya da yükleme başarısız (varsa önceki modül yüklü)
			Unavailable,	// derleyici (Visual Studio / Build Tools) bulunamadı
		};

		explicit ScriptingSystem(const Project& project);
		~ScriptingSystem();
		ScriptingSystem(const ScriptingSystem&) = delete;
		ScriptingSystem& operator=(const ScriptingSystem&) = delete;

		// Proje açılırken, sahneden önce: modül güncelse hemen yüklenir (sahne açılınca script'leri bulunur); değilse derleme
		// başlar ve bitince sahnedeki script'ler çözülür.
		void initialize();
		// Her frame. editScene: düzenlenen sahne; canReload: Edit modunda mı.
		void update(Scene& editScene, bool canReload);
		// Kapanırken, düzenlenen sahne yok edildikten sonra: derlemeyi durdurur, modülü boşaltır.
		void shutdown();

		// "Script'leri derle": değişiklik olmasa da derler.
		void requestCompile() { m_compileRequested = true; }
		// IDE'de açmadan önce: proje dosyaları (çözüm, F5 ayarları) güncel olsun (projede script olmasa da).
		bool ensureProjectFiles();
		// Play'den hemen önce (Visual Studio'da F5): derleme sürüyorsa false (beklenir); en yeni modül yüklü değilse şimdi
		// yükler (Edit modunda) ve true. Böylece oyun, Visual Studio'nun az önce derlediği kodla başlar.
		bool prepareForPlay(Scene& editScene);
		// Son çağrıdan beri biriken notlar.
		std::vector<Notification> takeNotifications() { return std::exchange(m_notifications, {}); }

		Status getStatus() const;
		bool isCompiling() const { return m_builder.isRunning() || m_compileRequested; }
		bool isReloadPending() const { return m_reloadPending; }
		const std::vector<ScriptDiagnostic>& getDiagnostics() const { return m_diagnostics; }
		size_t getErrorCount() const;
		size_t getWarningCount() const;
		double getLastCompileSeconds() const { return m_lastCompileSeconds; }
		// Modül her (yeniden) yüklendiğinde artar.
		uint32_t getReloadCount() const { return m_reloadCount; }
		const ScriptModule& getModule() const { return m_module; }
		const ScriptProjectPaths& getPaths() const { return m_paths; }
	private:
		std::vector<std::filesystem::path> collectScripts() const;
		bool isProjectScript(const std::filesystem::path& path) const;
		bool isModuleFresh(const std::vector<std::filesystem::path>& scripts) const;
		// Editörün ve Visual Studio'nun çıktılarından en yeni olanı (yoksa boş).
		std::filesystem::path getNewestLibrary() const;
		bool isNewerLibraryAvailable() const;
		void notify(Notification::Kind kind, std::string text) { m_notifications.push_back({ kind, std::move(text) }); }
		void startBuild();
		void onBuildFinished(const ScriptBuilder::Result& result);
		void checkExternalBuild();
		void reload(Scene& scene);
		void cleanOldPdbs() const;
		std::string displayPath(const std::filesystem::path& path) const;

		ScriptProjectPaths m_paths;
		ScriptBuilder m_builder;
		ScriptModule m_module;
		std::unique_ptr<FileWatcher> m_watcher;
		std::vector<ScriptDiagnostic> m_diagnostics;
		Status m_status = Status::NoScripts;
		bool m_compileRequested = false;
		bool m_reloadPending = false;
		bool m_unloadPending = false;
		uint32_t m_reloadCount = 0;
		double m_lastCompileSeconds = 0.0;
		bool m_unavailableReported = false;
		bool m_canReload = true;					// son update'te Edit modunda mıydı
		bool m_ownBuildFinished = false;			// bekleyen yükleme editörün kendi derlemesinden mi
		std::vector<std::string> m_changedScripts;	// derlemeyi tetikleyen dosyalar (not için)
		std::vector<Notification> m_notifications;

		// Dışarıda (Visual Studio'dan) derlenen DLL: değiştiği görülen zaman ve o zamandan beri sabit mi.
		std::chrono::steady_clock::time_point m_lastExternalCheck{};
		std::filesystem::file_time_type m_observedWriteTime{};
		std::filesystem::file_time_type m_failedWriteTime{};
		int m_stableChecks = 0;
	};
}
