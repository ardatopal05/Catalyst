#include <doctest/doctest.h>
#include "Core/FileSystem/FileSystem.h"

#include <filesystem>
#include <fstream>

using namespace Catalyst;

namespace {
	// Her test kendi geçici klasörünü "test://" olarak bağlar ve sonunda temizler.
	struct TestMount {
		std::filesystem::path root;

		TestMount() {
			root = std::filesystem::temp_directory_path() / "catalyst-fs-tests";
			std::filesystem::remove_all(root);
			std::filesystem::create_directories(root / "shaders");
			std::ofstream(root / "shaders" / "a.txt", std::ios::binary) << "merhaba";
			FileSystem::mount("test", root);
		}
		~TestMount() {
			FileSystem::unmount("test");
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
		}
	};
}

TEST_SUITE("FileSystem") {
	TEST_CASE("sanal yol bağlanan köke göre çözülür") {
		TestMount mount;
		auto resolved = FileSystem::resolve("test://shaders/a.txt");
		CHECK(resolved == (std::filesystem::absolute(mount.root) / "shaders" / "a.txt").lexically_normal());
		CHECK(FileSystem::exists("test://shaders/a.txt"));
		CHECK_FALSE(FileSystem::exists("test://shaders/yok.txt"));
	}

	TEST_CASE("readText dosyanın içeriğini verir") {
		TestMount mount;
		auto text = FileSystem::readText("test://shaders/a.txt");
		REQUIRE(text.has_value());
		CHECK(*text == "merhaba");
		CHECK_FALSE(FileSystem::readText("test://yok.txt").has_value());
	}

	TEST_CASE("kökün dışına çıkan yollar reddedilir") {
		TestMount mount;
		CHECK(FileSystem::resolve("test://../dışarı.txt").empty());
		CHECK(FileSystem::resolve("test://shaders/../../dışarı.txt").empty());
		// Kök içinde kalan ".." serbest
		CHECK_FALSE(FileSystem::resolve("test://shaders/../shaders/a.txt").empty());
	}

	TEST_CASE("bilinmeyen scheme boş yol döner") {
		CHECK(FileSystem::resolve("bilinmeyen://x.txt").empty());
		CHECK_FALSE(FileSystem::isMounted("bilinmeyen"));
	}

	TEST_CASE("scheme içermeyen yol olduğu gibi kullanılır") {
		CHECK_FALSE(FileSystem::isVirtualPath("assets/x.png"));
		CHECK(FileSystem::isVirtualPath("engine://x.png"));
		CHECK(FileSystem::resolve("assets/x.png") == std::filesystem::path("assets/x.png").lexically_normal());
	}

	TEST_CASE("unmount sonrası scheme çözülmez") {
		{
			TestMount mount;
			CHECK(FileSystem::isMounted("test"));
		}
		CHECK_FALSE(FileSystem::isMounted("test"));
		CHECK(FileSystem::resolve("test://shaders/a.txt").empty());
	}
}
