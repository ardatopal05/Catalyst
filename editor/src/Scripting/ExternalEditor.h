#pragma once
#include "Scripting/ScriptProject.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace Catalyst::Editor {
	// Script'lerin açıldığı program (roadmap 8.5); Tercihler'den seçilir.
	enum class ExternalEditorKind : uint8_t {
		VisualStudio,		// projenin çözümü (Library/ScriptBuild/<Proje>.sln): IntelliSense, F5 ile hata ayıklama
		VisualStudioCode,	// proje klasörü (+ .vscode/c_cpp_properties.json)
		System,				// Windows'un .h/.cpp için varsayılan programı
	};

	// Bir mesajdaki kaynak konumu: "Assets\Scripts\Player.h(12,9): error C2065: ..." (derleyici, Console).
	struct SourceLocation {
		std::filesystem::path file;
		int line = 0;
		int column = 0;
	};

	// Script'leri IDE'de açar. Visual Studio'da dosya, projenin çözümünü açmış olan Visual Studio'da (başka bir çözümü
	// açık olan, ör. motorun kendisi, kullanılmaz) ilgili satırda açılır; böyle bir Visual Studio yoksa önce çözüm açılır.
	// İşler arka planda (VS meşgulken ya da açılırken editör donmaz); sonuçları Console'a yazar.
	class ExternalEditor {
	public:
		explicit ExternalEditor(ScriptProjectPaths paths);
		~ExternalEditor();
		ExternalEditor(const ExternalEditor&) = delete;
		ExternalEditor& operator=(const ExternalEditor&) = delete;

		static const char* getName(ExternalEditorKind kind);
		static std::string_view toString(ExternalEditorKind kind);
		static std::optional<ExternalEditorKind> fromString(std::string_view text);
		// Programın yeri (devenv.exe, code.cmd); System için boş yol. Bulunamazsa nullopt. Sonuçlar önbellekte.
		static std::optional<std::filesystem::path> find(ExternalEditorKind kind);
		// Kurulu olan ilk: Visual Studio, VS Code, sistem.
		static ExternalEditorKind getDefault();

		// line > 0 ise o satırda (column > 0 ise o sütunda).
		void openFile(ExternalEditorKind kind, const std::filesystem::path& file, int line = 0, int column = 0);
		// Çözümü (VS) ya da proje klasörünü (VS Code) açar; zaten açıksa öne getirir.
		void openProject(ExternalEditorKind kind);
		// Bekleyen ya da süren bir açma işi var mı (ör. Visual Studio'nun açılması bekleniyor).
		bool isBusy() const { return m_active.load() > 0; }

		// Çözümü solution olan Visual Studio'nun hata ayıklayıcısını sürece bağlar (F5'in açık editöre bağlanması). Çağıran
		// thread'de COM kullanır; birkaç saniye sürebilir.
		static bool attachDebugger(const std::filesystem::path& solution, uint32_t processId, std::string* error = nullptr);

		// "dosya(satır[,sütun]): ..." biçimindeki bir mesajdan konum; göreli yollar base'e göre çözülür. Yoksa nullopt.
		static std::optional<SourceLocation> parseLocation(std::string_view message, const std::filesystem::path& base);
	private:
		void post(std::function<void()> job);
		void run();
		void openInVisualStudio(const std::filesystem::path& file, int line, int column);
		void openInCode(const std::filesystem::path& file, int line, int column);
		void writeCodeSettings() const;

		ScriptProjectPaths m_paths;
		std::thread m_thread;
		std::mutex m_mutex;
		std::condition_variable m_wake;
		std::deque<std::function<void()>> m_jobs;
		bool m_stop = false;
		std::atomic<int> m_active{ 0 };
	};
}
