#pragma once
#include "Core/Base.h"
#include "Catalyst/UUID.h"
#include "RHI/GraphicsAPI.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Catalyst {
	// Projenin ayarları (.cproject dosyasında). Proje Ayarları penceresi bunları düzenler.
	struct ProjectSettings {
		std::string name = "Yeni Proje";
		std::filesystem::path assetsDirectory = "Assets";	// köke göre; asset'ler, .meta'lar, sahneler burada
		// Oyun kodu (GameModule, roadmap 8.2), köke göre. Boşsa asset klasörünün tamamı (Unity'deki gibi: script'ler
		// Assets'in herhangi bir yerinde olabilir).
		std::filesystem::path scriptsDirectory;
		UUID startScene = UUID::invalid();					// oyunun ilk açılan sahnesi; editör de son açık sahne yoksa bununla başlar
		GraphicsAPI graphicsAPI = GraphicsAPI::OpenGL;		// editör ve oyun bu API ile açılır (çalışırken değiştirilebilir)
	};

	// Bir oyun projesi (roadmap 2.4, 7.6). Klasör yapısı Unity'deki gibi:
	//
	//   MyGame/
	//   ├── MyGame.cproject    proje dosyası (YAML): ad, başlangıç sahnesi, grafik API'si
	//   ├── Assets/            kullanıcının her şeyi (sahneler, modeller, materyaller, script'ler) + .meta'lar
	//   └── Library/           import / shader önbellekleri, editör düzeni (git'e girmez, silinirse yeniden üretilir)
	//
	// Motordaki project:// sanal yolu projenin köküne bağlanır (Application, ApplicationSpecification::projectDirectory).
	class CATALYST_API Project {
	public:
		static constexpr std::string_view Extension = ".cproject";
		static constexpr uint32_t FormatVersion = 1;

		// path: .cproject dosyası ya da onu içeren klasör (klasörde tek bir .cproject olmalı).
		static std::optional<Project> load(const std::filesystem::path& path, std::string* error = nullptr);
		// directory'de yeni proje: klasörü oluşturur (boş ya da olmayan bir klasör olmalı), şablon verilmişse içeriğini
		// kopyalar (şablonun .cproject'i hariç), Assets/ ve <ad>.cproject yazar.
		static std::optional<Project> create(const std::filesystem::path& directory, std::string_view name,
			const std::filesystem::path& templateDirectory = {}, std::string* error = nullptr);

		bool save(std::string* error = nullptr) const;

		const std::filesystem::path& getRoot() const { return m_root; }
		const std::filesystem::path& getFilePath() const { return m_file; }
		std::filesystem::path getAssetsDirectory() const { return m_root / m_settings.assetsDirectory; }
		std::filesystem::path getLibraryDirectory() const { return m_root / "Library"; }
		std::filesystem::path getScriptsDirectory() const {
			return m_root / (m_settings.scriptsDirectory.empty() ? m_settings.assetsDirectory : m_settings.scriptsDirectory);
		}

		ProjectSettings& getSettings() { return m_settings; }
		const ProjectSettings& getSettings() const { return m_settings; }

		static std::optional<GraphicsAPI> graphicsAPIFromString(std::string_view text);
	private:
		std::filesystem::path m_root;
		std::filesystem::path m_file;
		ProjectSettings m_settings;
	};
}
