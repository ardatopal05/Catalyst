#pragma once
#include "Scripting/ScriptProject.h"

#include "Platform/ChildProcess.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst::Editor {
	// Derleyicinin bir mesajı (dosya:satır, Console'da gösterilir; tıklanınca IDE'de açılır).
	struct ScriptDiagnostic {
		enum class Severity : uint8_t { Error, Warning };
		Severity severity = Severity::Error;
		std::filesystem::path file;	// boş olabilir (ör. linker)
		int line = 0;
		int column = 0;
		std::string code;			// C2065, LNK2019, MSB3073, CHT100...
		std::string message;
	};

	// Oyun modülünü arka planda MSBuild ile derler (roadmap 8.2). MSBuild'in yeri vswhere ile bulunur (Visual Studio ya da
	// "Build Tools for Visual Studio" kurulumuyla gelir). Derleme ayrı bir süreç: editör donmaz.
	class ScriptBuilder {
	public:
		struct Result {
			bool success = false;
			int exitCode = -1;
			std::vector<ScriptDiagnostic> diagnostics;
			std::string output;
			double seconds = 0.0;
		};

		ScriptBuilder() = default;
		ScriptBuilder(const ScriptBuilder&) = delete;
		ScriptBuilder& operator=(const ScriptBuilder&) = delete;

		// Bulunamazsa nullopt ve error (kullanıcıya gösterilecek açıklama). Sonuç önbelleğe alınır.
		static std::optional<std::filesystem::path> findMSBuild(std::string* error = nullptr);
		// Visual Studio Installer'ın vswhere'ini çalıştırır; çıktısı (UTF-8 için -utf8 verin). vswhere yoksa ya da hata
		// verirse nullopt.
		static std::optional<std::string> runVswhere(const std::vector<std::string>& arguments);

		bool start(const ScriptProjectPaths& paths, std::string* error = nullptr);
		bool isRunning() const { return m_process != nullptr; }
		// Derleme bittiyse sonucu (bir kez) döner.
		std::optional<Result> poll();
		void cancel();

		// MSBuild/cl/link/HeaderTool çıktısından mesajlar (yinelenenler bir kez).
		static std::vector<ScriptDiagnostic> parseOutput(std::string_view output);
	private:
		std::unique_ptr<ChildProcess> m_process;
		std::chrono::steady_clock::time_point m_started;
	};
}
