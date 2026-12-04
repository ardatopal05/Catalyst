#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst {
	class Project;
}

namespace Catalyst::Editor {
	struct RecentProject {
		std::filesystem::path file;		// .cproject
		std::string name;
		std::string lastOpened;			// "2026-11-30 14:05"
	};

	// Kullanıcıya özel editör tercihleri (projeden bağımsız): %APPDATA%\Catalyst\EditorPreferences.yaml. Hub'ın son
	// projeler listesi de burada.
	struct EditorPreferences {
		float uiScale = 1.0f;				// arayüz ölçeği (yazı tipi + boşluklar); editör yeniden açılınca uygulanır
		bool clearConsoleOnPlay = true;
		bool muteGameAudio = false;			// Oyun görünümündeki "sesi kapat"
		// Script'lerin açıldığı program (Scripting/ExternalEditor: "VisualStudio", "VisualStudioCode", "System"). Boşsa
		// kurulu olan ilki.
		std::string externalEditor;
		std::vector<RecentProject> recentProjects;
		// false: save() diske yazmaz (editörün self-test'leri kullanıcının listesini ve tercihlerini değiştirmesin).
		bool persistent = true;

		static std::filesystem::path getDirectory();
		static EditorPreferences load();
		void save() const;
		// Listenin başına alır (en fazla 20).
		void addRecent(const Project& project);
		void removeRecent(const std::filesystem::path& file);
	};

	// Windows yardımcıları
	namespace Platform {
		// Klasör seçme penceresi; iptal edilirse boş.
		std::optional<std::filesystem::path> pickFolder(const wchar_t* title, const std::filesystem::path& start = {});
		// Dosya seçme penceresi (filterName: "Catalyst projesi", filterPattern: "*.cproject"); iptal edilirse boş.
		std::optional<std::filesystem::path> pickFile(const wchar_t* title, const wchar_t* filterName, const wchar_t* filterPattern,
			const std::filesystem::path& start = {});
		// Editörü bir projeyle yeni bir süreç olarak başlatır (Hub -> editör).
		bool launchEditor(const std::filesystem::path& project, const std::string& extraArguments = {});
		std::filesystem::path getDocumentsDirectory();
	}
}
