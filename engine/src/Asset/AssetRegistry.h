#pragma once
#include "Core/Base.h"
#include "Asset/AssetTypes.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Catalyst {
	// Asset kayıt defteri (roadmap 6.3): kimlik <-> yol <-> tip. Asset klasöründeki her kaynak dosyanın yanında bir
	// ".meta" dosyası durur (kimlik + import ayarları + alt asset'ler). Dosya .meta'sıyla birlikte taşınsa ya da adı
	// değişse de kimlik aynı kalır; sahneler asset'lere kimlikle bağlı olduğu için referanslar kopmaz (Unity'deki gibi).
	//
	// Yalnızca CPU tarafı: dosyaları tarar, .meta'ları okur/yazar. GPU nesneleri AssetManager'da.
	class CATALYST_API AssetRegistry {
	public:
		static constexpr uint32_t MetaFormatVersion = 1;
		static constexpr std::string_view MetaExtension = ".meta";

		// root'u (asset klasörü) baştan tarar. .meta'sı olmayan dosyalara yenisi yazılır; aynı kimliği taşıyan iki dosya
		// (ör. .meta'sıyla kopyalanmış) varsa sonradan bulunana yeni kimlik verilir.
		void scan(const std::filesystem::path& root);
		const std::filesystem::path& getRoot() const { return m_root; }

		const AssetMetadata* get(UUID id) const;
		AssetMetadata* getMutable(UUID id);
		// Asset klasörüne göre yol ('/' ya da '\\'; Windows'ta büyük/küçük harf fark etmez).
		const AssetMetadata* findByPath(std::string_view path) const;
		std::vector<const AssetMetadata*> getAll() const;

		// Dosyası olmayan asset'ler (motorun hazır asset'leri, kodda oluşturulanlar) ve alt asset'ler.
		void add(AssetMetadata metadata);
		void remove(UUID id);

		// Dosya olayları (FileWatcher). Eklenen dosyanın .meta'sı okunur; kimlik başka bir yolda kayıtlıysa ve o dosya
		// artık yoksa bu bir taşımadır: kimlik korunur, yol güncellenir. Eklenen/güncellenen girdi döner.
		const AssetMetadata* onFileAdded(const std::filesystem::path& absolutePath);
		// Silinen dosyanın girdisi "missing" işaretlenir (kimlik unutulmaz: dosya geri gelirse aynı asset).
		void onFileRemoved(const std::filesystem::path& absolutePath);

		// Girdinin .meta dosyasını yazar (import ayarları ya da alt asset listesi değişince).
		bool writeMeta(const AssetMetadata& metadata) const;

		std::filesystem::path getAbsolutePath(const AssetMetadata& metadata) const;
		// Kökün dışındaysa boş.
		std::string makeRelative(const std::filesystem::path& absolutePath) const;
		static std::filesystem::path getMetaPath(const std::filesystem::path& assetPath);
	private:
		// Bir kaynak dosyayı kaydeder (scan ve onFileAdded'in ortak yolu).
		AssetMetadata* registerFile(const std::filesystem::path& absolutePath);
		bool readMeta(const std::filesystem::path& metaPath, AssetMetadata& metadata) const;
		static std::string makeKey(std::string_view path);
		void indexPath(const AssetMetadata& metadata);

		std::filesystem::path m_root;
		std::unordered_map<UUID, AssetMetadata> m_assets;
		std::unordered_map<std::string, UUID> m_byPath;	// küçük harfli, '/' ile
	};
}
