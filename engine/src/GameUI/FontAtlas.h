#pragma once
#include "Core/Base.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Catalyst {
	// Atlastaki bir harf (glif). Ölçüler "em" cinsinden: yazı boyutuyla çarpılınca UI birimi olur.
	struct FontGlyph {
		uint32_t codepoint = 0;
		float advance = 0.0f;		// kalemin bu harften sonra ilerlediği mesafe
		// Harfin dörtgeni, satır tabanına (baseline) göre, +Y yukarı. Boşluk gibi şekilsiz harflerde hepsi 0.
		float left = 0.0f, bottom = 0.0f, right = 0.0f, top = 0.0f;
		// Atlastaki yeri (UV, sol üst orijin: v0 üst kenar).
		float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;

		bool hasShape() const { return right > left && top > bottom; }
	};

	struct FontKerningPair {
		uint64_t key = 0;		// (ilk << 32) | ikinci
		float value = 0.0f;		// em: advance'a eklenir (çoğunlukla negatif)
	};

	// Bir yazı tipinin oyun arayüzü için hazırlanmış hali: harflerin MTSDF atlası (her boyutta keskin çizilir) ve ölçüleri.
	// Atlas RGBA8: RGB çok kanallı uzaklık alanı (köşeler keskin), A gerçek uzaklık (dış çizgi ve yumuşak kenarlar).
	struct FontData {
		float ascender = 0.8f;		// em: satır tabanından yukarı
		float descender = -0.2f;	// em: satır tabanından aşağı (negatif)
		float lineHeight = 1.2f;	// em: ardışık satır tabanları arası
		float distanceRange = 8.0f;	// uzaklık alanının genişliği (atlas pikseli)
		float atlasEmSize = 48.0f;	// atlasta bir em kaç piksel
		uint32_t atlasWidth = 0;
		uint32_t atlasHeight = 0;
		// Değişken yazı tiplerinde kalınlık ekseni (yoksa hepsi 0): kullanılan değer ve aralığı.
		float weight = 0.0f;
		float weightMin = 0.0f, weightMax = 0.0f, weightDefault = 0.0f;
		std::vector<uint8_t> pixels;			// RGBA8, satırlar yukarıdan aşağı
		std::vector<FontGlyph> glyphs;			// codepoint'e göre sıralı
		std::vector<FontKerningPair> kerning;	// key'e göre sıralı

		CATALYST_API const FontGlyph* findGlyph(uint32_t codepoint) const;
		// İki harf arasındaki boşluk düzeltmesi (em). Çifti yoksa 0.
		CATALYST_API float getKerning(uint32_t first, uint32_t second) const;
	};

	namespace FontAtlas {
		// Önbellek biçiminin sürümü: üretim ayarları ya da biçim değişince artar (eski önbellekler yeniden üretilir).
		inline constexpr uint32_t CacheVersion = 2;

		// Atlasa konan harfler: Latin (Türkçe dahil: ç, ğ, ı, İ, ö, ş, ü), noktalama, para birimleri, oklar.
		CATALYST_API std::vector<uint32_t> defaultCharset();

		// Yazı tipi dosyasının (.ttf/.otf) içeriğinden atlas üretir. codepoints boşsa defaultCharset. weight > 0 ve yazı tipi
		// değişkense kalınlık ekseni bu değere ayarlanır (aralığına sığdırılarak). Okunamazsa nullptr ve error.
		CATALYST_API std::shared_ptr<FontData> generate(std::span<const uint8_t> fontFile, std::string* error = nullptr,
			std::span<const uint32_t> codepoints = {}, float weight = 0.0f);

		// Dosyadan: önbellek (cacheFile; boşsa kullanılmaz) kaynakla ve kalınlıkla aynıysa ondan okur, değilse üretip yazar.
		CATALYST_API std::shared_ptr<FontData> import(const std::filesystem::path& source, const std::filesystem::path& cacheFile,
			std::string* error = nullptr, bool* fromCache = nullptr, float weight = 0.0f);
	}
}
