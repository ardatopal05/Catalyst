#include <doctest/doctest.h>
#include "Core/FileSystem/PathText.h"
#include "Asset/AssetRegistry.h"
#include "Asset/EditorAssetManager.h"
#include "Serialization/Yaml.h"

#include <filesystem>
#include <fstream>

using namespace Catalyst;

namespace {
	// Testin kendi geçici asset klasörü.
	struct TempProject {
		std::filesystem::path root;
		explicit TempProject(const char* name) {
			root = std::filesystem::temp_directory_path() / "catalyst-asset-tests" / name;
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
			std::filesystem::create_directories(root);
		}
		~TempProject() {
			std::error_code ec;
			std::filesystem::remove_all(root, ec);
		}
		void write(const std::string& relative, const std::string& content = "x") const {
			const std::filesystem::path path = root / relative;
			std::filesystem::create_directories(path.parent_path());
			std::ofstream(path, std::ios::binary) << content;
		}
		void move(const std::string& from, const std::string& to) const {
			std::filesystem::create_directories((root / to).parent_path());
			std::filesystem::rename(root / from, root / to);
		}
	};
}

TEST_SUITE("AssetRegistry") {
	TEST_CASE("tarama: her asset'e .meta yazılır, kimlik kalıcıdır") {
		TempProject project("scan");
		project.write("textures/Tugla.png");
		project.write("textures/Tugla_normal.png");
		project.write("materials/Duvar.cmat", "formatVersion: 1\n");
		project.write("notlar.txt");	// asset değil
		AssetRegistry registry;
		registry.scan(project.root);

		const AssetMetadata* brick = registry.findByPath("textures/Tugla.png");
		REQUIRE(brick != nullptr);
		CHECK(brick->type == AssetType::Texture);
		CHECK(brick->texture.sRGB);
		CHECK_FALSE(registry.findByPath("textures/Tugla_normal.png")->texture.sRGB);	// normal map: linear
		CHECK(registry.findByPath("TEXTURES\\tugla.png") == brick);	// Windows: büyük/küçük harf ve ayraç fark etmez
		CHECK(registry.findByPath("materials/Duvar.cmat")->type == AssetType::Material);
		CHECK(registry.findByPath("notlar.txt") == nullptr);
		CHECK(std::filesystem::exists(project.root / "textures/Tugla.png.meta"));

		const UUID id = brick->id;
		AssetRegistry again;
		again.scan(project.root);
		CHECK(again.findByPath("textures/Tugla.png")->id == id);
	}

	TEST_CASE("yazı tipi import ayarı (kalınlık) .meta'ya yazılır ve okunur") {
		TempProject project("font");
		project.write("fonts/Baslik.ttf");
		AssetRegistry registry;
		registry.scan(project.root);
		AssetMetadata* font = registry.getMutable(registry.findByPath("fonts/Baslik.ttf")->id);
		REQUIRE(font != nullptr);
		CHECK(font->type == AssetType::Font);
		CHECK(font->font.weight == 0.0f);
		font->font.weight = 800.0f;
		REQUIRE(registry.writeMeta(*font));

		AssetRegistry again;
		again.scan(project.root);
		CHECK(again.findByPath("fonts/Baslik.ttf")->font.weight == 800.0f);
	}

	TEST_CASE("dosya .meta'sıyla taşınınca ya da adı değişince kimlik aynı kalır") {
		TempProject project("move");
		project.write("Tugla.png");
		AssetRegistry registry;
		registry.scan(project.root);
		const UUID id = registry.findByPath("Tugla.png")->id;

		project.move("Tugla.png", "duvarlar/Kirmizi Tugla.png");
		project.move("Tugla.png.meta", "duvarlar/Kirmizi Tugla.png.meta");
		AssetRegistry reopened;
		reopened.scan(project.root);
		REQUIRE(reopened.get(id) != nullptr);
		CHECK(reopened.get(id)->path == "duvarlar/Kirmizi Tugla.png");

		// Çalışırken (FileWatcher olayları): silinen + eklenen = taşıma.
		project.move("duvarlar/Kirmizi Tugla.png", "Tugla.png");
		project.move("duvarlar/Kirmizi Tugla.png.meta", "Tugla.png.meta");
		reopened.onFileRemoved(project.root / "duvarlar/Kirmizi Tugla.png");
		CHECK(reopened.get(id)->missing);
		reopened.onFileAdded(project.root / "Tugla.png");
		CHECK(reopened.get(id)->path == "Tugla.png");
		CHECK_FALSE(reopened.get(id)->missing);
		CHECK(reopened.findByPath("duvarlar/Kirmizi Tugla.png") == nullptr);
	}

	TEST_CASE(".meta'sıyla kopyalanan dosya yeni kimlik alır") {
		TempProject project("copy");
		project.write("a.png");
		AssetRegistry registry;
		registry.scan(project.root);
		const UUID id = registry.findByPath("a.png")->id;
		std::filesystem::copy_file(project.root / "a.png", project.root / "b.png");
		std::filesystem::copy_file(project.root / "a.png.meta", project.root / "b.png.meta");
		registry.scan(project.root);
		CHECK(registry.findByPath("a.png")->id == id);
		CHECK(registry.findByPath("b.png")->id != id);
	}

	TEST_CASE("asset yöneticisi (GPU'suz): hazır asset'ler, yol ile bulma") {
		TempProject project("manager");
		project.write("materials/Kirmizi.cmat", "formatVersion: 1\nparameters:\n  BaseColor: [1, 0, 0, 1]\n");
		EditorAssetManager assets(nullptr, nullptr);
		assets.openProject(project.root, {});
		CHECK(assets.getMetadata(BuiltinAssets::CubeMesh)->builtin);
		CHECK(assets.getMetadata(BuiltinAssets::DefaultMaterial)->type == AssetType::Material);
		const UUID red = assets.findByPath("materials/Kirmizi.cmat");
		REQUIRE(red.isValid());
		const MaterialDefinition* definition = assets.getMaterialDefinition(red);
		REQUIRE(definition != nullptr);
		CHECK(definition->parameters.at("BaseColor") == Vector4(1.0f, 0.0f, 0.0f, 1.0f));
	}

	TEST_CASE("Türkçe ve kod sayfasında olmayan karakterli dosya adları: yol UTF-8, dosya bulunur") {
		TempProject project("utf8");
		for (const char* relative : { "Prefabs/Küçük Şişe.cmat", "材质/红色.cmat" }) {
			const std::filesystem::path path = project.root / PathText::fromUtf8(relative);
			std::filesystem::create_directories(path.parent_path());
			std::ofstream(path, std::ios::binary) << "formatVersion: 1\nparameters: {}\n";
		}
		EditorAssetManager assets(nullptr, nullptr);
		assets.openProject(project.root, {});
		const UUID turkish = assets.findByPath("Prefabs/Küçük Şişe.cmat");
		REQUIRE(turkish.isValid());
		CHECK(assets.getMetadata(turkish)->path == "Prefabs/Küçük Şişe.cmat");
		CHECK(assets.getMetadata(turkish)->name == "Küçük Şişe.cmat");
		CHECK(std::filesystem::exists(assets.getRegistry().getAbsolutePath(*assets.getMetadata(turkish))));
		CHECK(assets.getMaterialDefinition(turkish) != nullptr);
		const UUID chinese = assets.findByPath("材质/红色.cmat");
		REQUIRE(chinese.isValid());
		CHECK(std::filesystem::exists(assets.getRegistry().getAbsolutePath(*assets.getMetadata(chinese))));
	}

	TEST_CASE("alt asset kimlikleri modelin kimliğinden türetilir") {
		const UUID model(0x1111222233334444ull);
		CHECK(makeSubAssetID(model, AssetType::Mesh, 0) == makeSubAssetID(model, AssetType::Mesh, 0));
		CHECK(makeSubAssetID(model, AssetType::Mesh, 0) != makeSubAssetID(model, AssetType::Mesh, 1));
		CHECK(makeSubAssetID(model, AssetType::Mesh, 0) != makeSubAssetID(model, AssetType::Material, 0));
		CHECK(makeSubAssetID(model, AssetType::Mesh, 0).isValid());
	}
}
