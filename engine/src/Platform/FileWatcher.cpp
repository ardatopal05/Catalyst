#include "Platform/FileWatcher.h"
#include "Core/Log/EngineLog.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstring>
#include <string>

using namespace Catalyst;

FileWatcher::FileWatcher(std::filesystem::path directory) : m_directory(std::move(directory)) {
	m_directoryHandle = CreateFileW(m_directory.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
	if (m_directoryHandle == INVALID_HANDLE_VALUE) {
		m_directoryHandle = nullptr;
		CATALYST_CORE_WARN("FileWatcher: klasör izlenemiyor: {0}", m_directory.string());
		return;
	}
	m_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_valid = true;
	m_thread = std::thread([this] {
		SetThreadDescription(GetCurrentThread(), L"Catalyst FileWatcher");
		run();
	});
	// İlk ReadDirectoryChangesW çağrısı yapılana kadar bekle: kurucu döndükten sonraki her değişiklik yakalanır.
	WaitForSingleObject(static_cast<HANDLE>(m_readyEvent), 2000);
}

FileWatcher::~FileWatcher() {
	if (m_stopEvent)
		SetEvent(static_cast<HANDLE>(m_stopEvent));
	if (m_thread.joinable())
		m_thread.join();
	if (m_directoryHandle)
		CloseHandle(static_cast<HANDLE>(m_directoryHandle));
	if (m_stopEvent)
		CloseHandle(static_cast<HANDLE>(m_stopEvent));
	if (m_readyEvent)
		CloseHandle(static_cast<HANDLE>(m_readyEvent));
}

void FileWatcher::run() {
	const HANDLE directory = static_cast<HANDLE>(m_directoryHandle);
	const HANDLE stop = static_cast<HANDLE>(m_stopEvent);
	alignas(DWORD) static thread_local std::byte buffer[64 * 1024];
	OVERLAPPED overlapped{};
	overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	constexpr DWORD Filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;

	std::filesystem::path renamedFrom;
	for (;;) {
		ResetEvent(overlapped.hEvent);
		if (!ReadDirectoryChangesW(directory, buffer, sizeof(buffer), TRUE, Filter, nullptr, &overlapped, nullptr)) {
			CATALYST_CORE_WARN("FileWatcher: izleme durdu ({0}): hata {1}", m_directory.string(), GetLastError());
			break;
		}
		SetEvent(static_cast<HANDLE>(m_readyEvent));
		const HANDLE handles[2] = { stop, overlapped.hEvent };
		const DWORD wait = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
		if (wait != WAIT_OBJECT_0 + 1) {
			CancelIoEx(directory, &overlapped);
			WaitForSingleObject(overlapped.hEvent, 1000);
			break;
		}
		DWORD bytes = 0;
		if (!GetOverlappedResult(directory, &overlapped, &bytes, FALSE))
			continue;
		if (bytes == 0)
			continue;	// tampon taştı: çok fazla değişiklik (bir sonraki açılış taraması yakalar)

		std::vector<FileChange> changes;
		const std::byte* cursor = buffer;
		for (;;) {
			const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(cursor);
			const std::wstring name(info->FileName, info->FileNameLength / sizeof(WCHAR));
			const std::filesystem::path path = m_directory / name;
			switch (info->Action) {
			case FILE_ACTION_ADDED: changes.push_back({ FileChange::Action::Added, path, {} }); break;
			case FILE_ACTION_REMOVED: changes.push_back({ FileChange::Action::Removed, path, {} }); break;
			case FILE_ACTION_MODIFIED: changes.push_back({ FileChange::Action::Modified, path, {} }); break;
			case FILE_ACTION_RENAMED_OLD_NAME: renamedFrom = path; break;
			case FILE_ACTION_RENAMED_NEW_NAME: changes.push_back({ FileChange::Action::Renamed, path, renamedFrom }); break;
			default: break;
			}
			if (info->NextEntryOffset == 0)
				break;
			cursor += info->NextEntryOffset;
		}
		std::lock_guard lock(m_mutex);
		for (FileChange& change : changes) {
			// Aynı dosyanın art arda "değişti" olayları birleştirilir.
			const bool duplicate = change.action == FileChange::Action::Modified && !m_pending.empty() && m_pending.back().action == FileChange::Action::Modified
				&& m_pending.back().path == change.path;
			if (!duplicate)
				m_pending.push_back(std::move(change));
		}
		m_lastChange = std::chrono::steady_clock::now();
	}
	CloseHandle(overlapped.hEvent);
}

std::vector<FileChange> FileWatcher::poll(std::chrono::milliseconds settle) {
	std::lock_guard lock(m_mutex);
	if (m_pending.empty() || std::chrono::steady_clock::now() - m_lastChange < settle)
		return {};
	std::vector<FileChange> changes;
	changes.swap(m_pending);
	return changes;
}
