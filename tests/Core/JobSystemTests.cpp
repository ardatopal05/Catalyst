#include <doctest/doctest.h>
#include "Core/JobSystem.h"
#include "Platform/FileWatcher.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace Catalyst;

TEST_SUITE("JobSystem") {
	TEST_CASE("bütün işler çalışır, waitIdle hepsini bekler") {
		JobSystem jobs(3);
		CHECK(jobs.getWorkerCount() == 3);
		std::atomic<int> counter = 0;
		for (int i = 0; i < 1000; ++i)
			jobs.submit([&] { counter.fetch_add(1, std::memory_order_relaxed); });
		jobs.waitIdle();
		CHECK(counter.load() == 1000);

		// İşler başka iş ekleyebilir.
		jobs.submit([&] { jobs.submit([&] { counter.fetch_add(1); }); });
		jobs.waitIdle();
		CHECK(counter.load() == 1001);
	}
}

TEST_SUITE("FileWatcher") {
	TEST_CASE("eklenen, değişen ve silinen dosyalar bildirilir") {
		const std::filesystem::path directory = std::filesystem::temp_directory_path() / "catalyst-watcher-test";
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
		std::filesystem::create_directories(directory / "alt");
		FileWatcher watcher(directory);
		REQUIRE(watcher.isValid());

		std::ofstream(directory / "alt" / "a.txt") << "1";
		const auto waitFor = [&](auto predicate) {
			std::vector<FileChange> all;
			for (int i = 0; i < 60 && !predicate(all); ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				const std::vector<FileChange> changes = watcher.poll(std::chrono::milliseconds(20));
				all.insert(all.end(), changes.begin(), changes.end());
			}
			return all;
		};
		const auto hasChange = [&](const std::vector<FileChange>& changes, FileChange::Action action, const char* name) {
			return std::any_of(changes.begin(), changes.end(), [&](const FileChange& change) {
				return change.action == action && change.path.filename() == name;
			});
		};
		const auto added = waitFor([&](const auto& changes) { return hasChange(changes, FileChange::Action::Added, "a.txt"); });
		CHECK(hasChange(added, FileChange::Action::Added, "a.txt"));

		std::filesystem::rename(directory / "alt" / "a.txt", directory / "b.txt");
		const auto renamed = waitFor([&](const auto& changes) {
			return hasChange(changes, FileChange::Action::Renamed, "b.txt") || hasChange(changes, FileChange::Action::Added, "b.txt");
		});
		CHECK((hasChange(renamed, FileChange::Action::Renamed, "b.txt") || hasChange(renamed, FileChange::Action::Added, "b.txt")));

		std::filesystem::remove(directory / "b.txt");
		const auto removed = waitFor([&](const auto& changes) { return hasChange(changes, FileChange::Action::Removed, "b.txt"); });
		CHECK(hasChange(removed, FileChange::Action::Removed, "b.txt"));
		std::filesystem::remove_all(directory, ec);
	}
}
