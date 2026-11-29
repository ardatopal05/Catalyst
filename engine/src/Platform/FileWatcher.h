#pragma once
#include "Core/Base.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace Catalyst {
	struct FileChange {
		enum class Action : uint8_t { Added, Removed, Modified, Renamed };
		Action action = Action::Modified;
		std::filesystem::path path;		// mutlak
		std::filesystem::path oldPath;	// Renamed: eski yol
	};

	// Bir klasörü (alt klasörleriyle) izler (roadmap 6.3): dosya eklenince, silinince, değişince ya da taşınınca haber
	// verir. Windows'ta ReadDirectoryChangesW, kendi thread'inde; değişiklikler ana thread'de poll() ile alınır.
	// Sorgulama (zaman damgası okuma) yoktur: değişmeyen dosyaların maliyeti sıfır.
	class CATALYST_API FileWatcher {
	public:
		explicit FileWatcher(std::filesystem::path directory);
		~FileWatcher();
		FileWatcher(const FileWatcher&) = delete;
		FileWatcher& operator=(const FileWatcher&) = delete;

		bool isValid() const { return m_valid; }
		const std::filesystem::path& getDirectory() const { return m_directory; }

		// Son değişiklikten bu yana settle kadar sessizlik olduysa birikmiş değişiklikleri döner, yoksa boş. Editörler ve
		// Explorer bir dosyayı birkaç adımda yazar/taşır (dosya + .meta): hepsi bittikten sonra tek seferde işlenir.
		std::vector<FileChange> poll(std::chrono::milliseconds settle = std::chrono::milliseconds(150));
	private:
		void run();

		std::filesystem::path m_directory;
		void* m_directoryHandle = nullptr;	// HANDLE
		void* m_stopEvent = nullptr;		// HANDLE
		void* m_readyEvent = nullptr;		// HANDLE: izleme başladı
		std::thread m_thread;
		bool m_valid = false;

		std::mutex m_mutex;
		std::vector<FileChange> m_pending;
		std::chrono::steady_clock::time_point m_lastChange{};
	};
}
