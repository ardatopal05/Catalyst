#pragma once
#include "Core/Base.h"
#include "Catalyst/UUID.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	enum class AssetType : uint8_t { None, Texture, Mesh, Material, Shader, Model, Scene, Prefab, AudioClip, AnimationClip, Font };

	CATALYST_API const char* assetTypeName(AssetType type);
	CATALYST_API AssetType assetTypeFromString(std::string_view text);
	// Uzantıdan (".png", büyük/küçük harf fark etmez) asset tipi. Bilinmeyen uzantılı dosyalar asset sayılmaz (None).
	// Mesh'ler ve animasyon klipleri kendi dosyası olan asset değildir, modellerin alt asset'leridir.
	CATALYST_API AssetType assetTypeFromExtension(std::string_view extension);

	struct TextureImportSettings {
		bool sRGB = true;			// renk texture'ı; normal map / maske / veri için false (roadmap 3.3)
		bool generateMips = true;
	};

	// Ses dosyasının bellekte nasıl tutulduğu (Unity'deki Load Type).
	enum class AudioLoadType : uint8_t {
		Auto,			// kısa sesler (10 saniyeye kadar) açılmış, uzunlar sıkıştırılmış
		Decompressed,	// yüklenirken açılır: çalması en ucuz, bellekte büyük (efektler)
		Compressed,		// dosya olduğu gibi tutulur, çalarken açılır: bellekte küçük (müzik)
	};

	struct AudioImportSettings {
		AudioLoadType loadType = AudioLoadType::Auto;
	};

	// Yazı tipinin atlası nasıl üretilir.
	struct FontImportSettings {
		float weight = 0.0f;		// değişken yazı tiplerinde kalınlık (100 ince .. 900 siyah); 0: yazı tipinin varsayılanı
	};

	// Bir modelin içindeki asset (mesh, materyal, texture). Kimliği modelin .meta'sında saklanır: model yeniden
	// import edilse de sahnelerdeki referanslar kopmaz.
	struct SubAssetInfo {
		UUID id = UUID::invalid();
		AssetType type = AssetType::None;
		std::string name;
		uint32_t index = 0;		// modelin içindeki sırası (mesh / materyal / görüntü numarası)
	};

	// Asset kayıt defterindeki bir girdi (roadmap 6.3): kimlik, tip, yol, import ayarları.
	struct AssetMetadata {
		UUID id = UUID::invalid();
		AssetType type = AssetType::None;
		std::string path;			// asset klasörüne göre, '/' ile ("models/Lantern/Lantern.glb"); dosyasızlarda boş
		std::string name;			// gösterilen ad
		UUID parent = UUID::invalid();	// alt asset'lerde sahibi olan model
		uint32_t subIndex = 0;
		bool builtin = false;		// motorun hazır asset'i (sabit kimlikli)
		bool memoryOnly = false;	// kodda oluşturuldu, dosyası yok
		bool missing = false;		// dosyası silindi / taşındı (kimliği hâlâ biliniyor)
		TextureImportSettings texture;
		AudioImportSettings audio;
		FontImportSettings font;
		std::vector<SubAssetInfo> subAssets;	// Model

		bool hasFile() const { return !path.empty() && !builtin && !memoryOnly; }
	};

	// Motorun hazır asset'leri: kimlikleri sabit (sahne dosyalarında böyle yazılır).
	namespace BuiltinAssets {
		inline constexpr UUID WhiteTexture{ 0xCA7A11570000A001ull };
		inline constexpr UUID BlackTexture{ 0xCA7A11570000A002ull };
		inline constexpr UUID FlatNormalTexture{ 0xCA7A11570000A003ull };
		inline constexpr UUID MissingTexture{ 0xCA7A11570000A004ull };
		inline constexpr UUID LoadingTexture{ 0xCA7A11570000A005ull };	// yüklenen texture'lar hazır olana kadar
		inline constexpr UUID CubeMesh{ 0xCA7A11570000B001ull };
		inline constexpr UUID SphereMesh{ 0xCA7A11570000B002ull };
		inline constexpr UUID CapsuleMesh{ 0xCA7A11570000B003ull };
		inline constexpr UUID PlaneMesh{ 0xCA7A11570000B004ull };
		inline constexpr UUID QuadMesh{ 0xCA7A11570000B005ull };
		inline constexpr UUID DefaultMaterial{ 0xCA7A11570000C001ull };
		inline constexpr UUID LitShader{ 0xCA7A11570000D001ull };
		inline constexpr UUID DefaultFont{ 0xCA7A11570000E001ull };	// engine://fonts/Inter.ttf
	}

	// Alt asset kimliği: modelin kimliğinden ve alt asset'in sırasından türetilir (aynı model için hep aynı).
	CATALYST_API UUID makeSubAssetID(UUID parent, AssetType type, uint32_t index);
}
