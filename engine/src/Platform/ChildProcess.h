#pragma once
#include "Core/Base.h"

#include <chrono>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Catalyst {
	// Çıktısı yakalanan bir alt süreç (editör: script'leri derleyen MSBuild, onu bulan vswhere). stdout ve stderr birlikte,
	// ayrı bir thread'de toplanır. Süreç ve onun başlattığı süreçler (MSBuild -> cl.exe, link.exe) bir iş nesnesine
	// (Windows Job) bağlıdır: kill() ya da ChildProcess'in yok olması hepsini kapatır, geride süreç kalmaz.
	class CATALYST_API ChildProcess {
	public:
		struct Options {
			std::filesystem::path executable;
			std::vector<std::string> arguments;		// UTF-8; tırnaklama burada yapılır
			std::filesystem::path workingDirectory;	// boşsa bu sürecinki
			std::vector<std::pair<std::string, std::string>> environment;	// eklenen ya da değiştirilen değişkenler
		};

		struct Result {
			int exitCode = -1;
			std::string output;
		};

		ChildProcess() = default;
		~ChildProcess();
		ChildProcess(const ChildProcess&) = delete;
		ChildProcess& operator=(const ChildProcess&) = delete;

		bool start(const Options& options, std::string* error = nullptr);
		bool isStarted() const { return m_process != nullptr; }
		bool isRunning();
		// Bitmesini (ve çıktının tamamının okunmasını) bekler; zaman aşımında false.
		bool wait(std::chrono::milliseconds timeout);
		void kill();
		// Bittiyse çıkış kodu, yoksa -1.
		int getExitCode();
		// O ana kadarki çıktı, UTF-8. Geçerli UTF-8 olmayan çıktı (Windows araçları konsolun kod sayfasıyla yazar) çevrilir.
		std::string getOutput();

		// Kısa komutlar için (ör. vswhere): çalıştırır ve bekler. Başlatılamaz ya da zaman aşımına uğrarsa nullopt.
		static std::optional<Result> run(const Options& options, std::chrono::milliseconds timeout, std::string* error = nullptr);

		// Bağımsız bir süreç başlatır ve beklemez (editörün açtığı Visual Studio / VS Code): Job'a bağlanmaz, editör
		// kapanınca kapanmaz; çıktısı okunmaz. commandLine tırnaklanmış argümanlardır (UTF-8; çalıştırılan dosya hariç).
		static bool launchDetached(const std::filesystem::path& executable, const std::string& commandLine,
			const std::filesystem::path& workingDirectory = {}, std::string* error = nullptr, uint32_t* processId = nullptr);

		// Windows komut satırı kurallarıyla tırnaklanmış argüman (boşluk, tırnak ve ters bölüler).
		static std::string quoteArgument(const std::string& argument);
	private:
		void close();

		void* m_process = nullptr;	// HANDLE
		void* m_job = nullptr;		// HANDLE
		void* m_readPipe = nullptr;	// HANDLE
		std::thread m_reader;
		std::mutex m_mutex;
		std::string m_raw;
	};
}
