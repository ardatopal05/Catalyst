#include "GameUI/FontAtlas.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#include <msdf-atlas-gen/msdf-atlas-gen.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <climits>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>
#include <thread>
#include <type_traits>
#include <unordered_map>

using namespace Catalyst;

namespace {
	constexpr char Magic[4] = { 'C', 'F', 'N', 'T' };
	// Atlasta bir em 48 piksel: küçük yazılar da büyük başlıklar da keskin. Uzaklık alanı 8 piksel: dış çizgi en fazla
	// yazı boyunun ~%8'i kadar kalın olabilir.
	constexpr double AtlasEmSize = 48.0;
	constexpr double PixelRange = 8.0;
	constexpr double MiterLimit = 1.0;
	constexpr double MaxCornerAngle = 3.0;	// radyan: bundan keskin köşeler keskin kalır

	struct SourceStamp {
		uint64_t size = 0;
		int64_t writeTime = 0;
		float weight = 0.0f;		// istenen kalınlık (import ayarı)
		uint32_t reserved = 0;
		bool operator==(const SourceStamp&) const = default;
	};

	std::optional<SourceStamp> stampOf(const std::filesystem::path& source) {
		std::error_code ec;
		const uint64_t size = std::filesystem::file_size(source, ec);
		if (ec)
			return std::nullopt;
		const auto time = std::filesystem::last_write_time(source, ec);
		if (ec)
			return std::nullopt;
		return SourceStamp{ size, static_cast<int64_t>(time.time_since_epoch().count()) };
	}

	struct Header {
		float ascender, descender, lineHeight, distanceRange, atlasEmSize;
		uint32_t atlasWidth, atlasHeight;
		float weight, weightMin, weightMax, weightDefault;
	};

	template<typename T>
	void writeValue(std::ofstream& stream, const T& value) {
		static_assert(std::is_trivially_copyable_v<T>);
		stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
	}

	template<typename T>
	void writeArray(std::ofstream& stream, const std::vector<T>& values) {
		static_assert(std::is_trivially_copyable_v<T>);
		writeValue(stream, static_cast<uint64_t>(values.size()));
		if (!values.empty())
			stream.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(T)));
	}

	template<typename T>
	bool readValue(std::ifstream& stream, T& value) {
		static_assert(std::is_trivially_copyable_v<T>);
		stream.read(reinterpret_cast<char*>(&value), sizeof(T));
		return static_cast<bool>(stream);
	}

	template<typename T>
	bool readArray(std::ifstream& stream, std::vector<T>& values, uint64_t maxCount) {
		uint64_t count = 0;
		if (!readValue(stream, count) || count > maxCount)
			return false;
		values.resize(static_cast<size_t>(count));
		if (count > 0)
			stream.read(reinterpret_cast<char*>(values.data()), static_cast<std::streamsize>(count * sizeof(T)));
		return static_cast<bool>(stream);
	}

	bool writeCache(const std::filesystem::path& cacheFile, const SourceStamp& stamp, const FontData& font) {
		std::error_code ec;
		std::filesystem::create_directories(cacheFile.parent_path(), ec);
		std::filesystem::path temporary = cacheFile;
		temporary += ".tmp";
		{
			std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
			if (!stream)
				return false;
			stream.write(Magic, sizeof(Magic));
			writeValue(stream, FontAtlas::CacheVersion);
			writeValue(stream, stamp);
			writeValue(stream, Header{ font.ascender, font.descender, font.lineHeight, font.distanceRange, font.atlasEmSize, font.atlasWidth, font.atlasHeight,
				font.weight, font.weightMin, font.weightMax, font.weightDefault });
			writeArray(stream, font.glyphs);
			writeArray(stream, font.kerning);
			writeArray(stream, font.pixels);
			if (!stream)
				return false;
		}
		std::filesystem::rename(temporary, cacheFile, ec);
		if (ec) {
			std::filesystem::remove(temporary, ec);
			return false;
		}
		return true;
	}

	std::shared_ptr<FontData> readCache(const std::filesystem::path& cacheFile, const SourceStamp& expected) {
		CATALYST_PROFILE_FUNCTION();
		std::ifstream stream(cacheFile, std::ios::binary);
		if (!stream)
			return nullptr;
		char magic[4]{};
		stream.read(magic, sizeof(magic));
		uint32_t version = 0;
		SourceStamp stamp;
		Header header{};
		if (!stream || std::memcmp(magic, Magic, sizeof(Magic)) != 0 || !readValue(stream, version) || version != FontAtlas::CacheVersion
			|| !readValue(stream, stamp) || stamp != expected || !readValue(stream, header))
			return nullptr;
		auto font = std::make_shared<FontData>();
		font->ascender = header.ascender;
		font->descender = header.descender;
		font->lineHeight = header.lineHeight;
		font->distanceRange = header.distanceRange;
		font->atlasEmSize = header.atlasEmSize;
		font->atlasWidth = header.atlasWidth;
		font->atlasHeight = header.atlasHeight;
		font->weight = header.weight;
		font->weightMin = header.weightMin;
		font->weightMax = header.weightMax;
		font->weightDefault = header.weightDefault;
		if (header.atlasWidth == 0 || header.atlasHeight == 0 || header.atlasWidth > 16384 || header.atlasHeight > 16384
			|| !readArray(stream, font->glyphs, 1u << 20) || !readArray(stream, font->kerning, 1u << 24)
			|| !readArray(stream, font->pixels, 1ull << 30)
			|| font->pixels.size() != static_cast<size_t>(header.atlasWidth) * header.atlasHeight * 4)
			return nullptr;
		return font;
	}

	void addRange(std::vector<uint32_t>& out, uint32_t first, uint32_t last) {
		for (uint32_t codepoint = first; codepoint <= last; ++codepoint)
			out.push_back(codepoint);
	}
}

const FontGlyph* FontData::findGlyph(uint32_t codepoint) const {
	const auto it = std::lower_bound(glyphs.begin(), glyphs.end(), codepoint, [](const FontGlyph& glyph, uint32_t value) { return glyph.codepoint < value; });
	return it != glyphs.end() && it->codepoint == codepoint ? &*it : nullptr;
}

float FontData::getKerning(uint32_t first, uint32_t second) const {
	if (kerning.empty())
		return 0.0f;
	const uint64_t key = (static_cast<uint64_t>(first) << 32) | second;
	const auto it = std::lower_bound(kerning.begin(), kerning.end(), key, [](const FontKerningPair& pair, uint64_t value) { return pair.key < value; });
	return it != kerning.end() && it->key == key ? it->value : 0.0f;
}

std::vector<uint32_t> FontAtlas::defaultCharset() {
	std::vector<uint32_t> charset;
	addRange(charset, 0x20, 0x7E);		// ASCII
	addRange(charset, 0xA0, 0xFF);		// Latin-1 (é, ü, ö, ç, ×, °...)
	addRange(charset, 0x100, 0x17F);	// Latin Extended-A (ğ, ı, İ, ş...)
	for (const uint32_t codepoint : { 0x2013u, 0x2014u, 0x2018u, 0x2019u, 0x201Cu, 0x201Du, 0x2022u, 0x2026u, 0x20ACu, 0x20BAu, 0x2122u,
		0x2190u, 0x2191u, 0x2192u, 0x2193u, 0xFFFDu })
		charset.push_back(codepoint);
	return charset;
}

std::shared_ptr<FontData> FontAtlas::generate(std::span<const uint8_t> fontFile, std::string* error, std::span<const uint32_t> codepoints, float weight) {
	CATALYST_PROFILE_FUNCTION();
	const auto fail = [&](const char* message) -> std::shared_ptr<FontData> {
		if (error)
			*error = message;
		return nullptr;
	};
	if (fontFile.empty() || fontFile.size() > static_cast<size_t>(INT_MAX))
		return fail("dosya boş ya da çok büyük");
	msdfgen::FreetypeHandle* freetype = msdfgen::initializeFreetype();
	if (!freetype)
		return fail("FreeType başlatılamadı");
	msdfgen::FontHandle* handle = msdfgen::loadFontData(freetype, fontFile.data(), static_cast<int>(fontFile.size()));
	if (!handle) {
		msdfgen::deinitializeFreetype(freetype);
		return fail("yazı tipi okunamadı (bozuk ya da desteklenmeyen dosya)");
	}

	// Değişken yazı tipi: kalınlık ekseni (FreeType'ın verdiği adıyla; çoğunlukla "Weight").
	float weightUsed = 0.0f, weightMin = 0.0f, weightMax = 0.0f, weightDefault = 0.0f;
	{
		std::vector<msdfgen::FontVariationAxis> axes;
		if (msdfgen::listFontVariationAxes(axes, freetype, handle)) {
			for (const msdfgen::FontVariationAxis& axis : axes) {
				std::string name = axis.name ? axis.name : "";
				std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (name != "weight" && name != "wght")
					continue;
				weightMin = static_cast<float>(axis.minValue);
				weightMax = static_cast<float>(axis.maxValue);
				weightDefault = static_cast<float>(axis.defaultValue);
				weightUsed = weightDefault;
				if (weight > 0.0f) {
					const double value = std::clamp(static_cast<double>(weight), axis.minValue, axis.maxValue);
					if (msdfgen::setFontVariationAxis(freetype, handle, axis.name, value))
						weightUsed = static_cast<float>(value);
				}
				break;
			}
		}
	}

	// Harflerin şekilleri em biriminde (fontScale 1: bir em = 1).
	std::vector<msdf_atlas::GlyphGeometry> glyphs;
	msdf_atlas::FontGeometry geometry(&glyphs);
	msdf_atlas::Charset charset;
	const std::vector<uint32_t> defaults = codepoints.empty() ? defaultCharset() : std::vector<uint32_t>();
	for (const uint32_t codepoint : codepoints.empty() ? std::span<const uint32_t>(defaults) : codepoints)
		charset.add(codepoint);
	const int loaded = geometry.loadCharset(handle, 1.0, charset, false, true);
	const msdfgen::FontMetrics metrics = geometry.getMetrics();
	msdfgen::destroyFont(handle);
	msdfgen::deinitializeFreetype(freetype);
	if (loaded <= 0 || glyphs.empty())
		return fail("yazı tipinde kullanılabilir harf yok");

	for (msdf_atlas::GlyphGeometry& glyph : glyphs)
		glyph.edgeColoring(&msdfgen::edgeColoringInkTrap, MaxCornerAngle, 0);
	msdf_atlas::TightAtlasPacker packer;
	packer.setDimensionsConstraint(msdf_atlas::DimensionsConstraint::MULTIPLE_OF_FOUR_SQUARE);
	packer.setScale(AtlasEmSize);
	packer.setPixelRange(msdfgen::Range(PixelRange));
	packer.setMiterLimit(MiterLimit);
	if (packer.pack(glyphs.data(), static_cast<int>(glyphs.size())) != 0)
		return fail("harfler atlasa sığmadı");
	int width = 0, height = 0;
	packer.getDimensions(width, height);
	if (width <= 0 || height <= 0)
		return fail("atlas boyutu hesaplanamadı");

	// Çok kanallı + gerçek uzaklık (MTSDF). Skia olmadan şekiller önişlenmez: üst üste binen konturlar (değişken yazı
	// tipleri) için örtüşme desteği ve tarama çizgisi düzeltmesi açık.
	msdf_atlas::ImmediateAtlasGenerator<float, 4, msdf_atlas::mtsdfGenerator, msdf_atlas::BitmapAtlasStorage<msdf_atlas::byte, 4>> generator(width, height);
	msdf_atlas::GeneratorAttributes attributes;
	attributes.config.overlapSupport = true;
	attributes.scanlinePass = true;
	generator.setAttributes(attributes);
	generator.setThreadCount(static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 8u)));
	generator.generate(glyphs.data(), static_cast<int>(glyphs.size()));
	const msdfgen::BitmapConstRef<msdf_atlas::byte, 4> bitmap = generator.atlasStorage();

	auto font = std::make_shared<FontData>();
	font->ascender = static_cast<float>(metrics.ascenderY);
	font->descender = static_cast<float>(metrics.descenderY);
	font->lineHeight = static_cast<float>(metrics.lineHeight);
	if (font->lineHeight <= 0.0f)
		font->lineHeight = font->ascender - font->descender;
	font->distanceRange = static_cast<float>(PixelRange);
	font->atlasEmSize = static_cast<float>(AtlasEmSize);
	font->atlasWidth = static_cast<uint32_t>(width);
	font->atlasHeight = static_cast<uint32_t>(height);
	font->weight = weightUsed;
	font->weightMin = weightMin;
	font->weightMax = weightMax;
	font->weightDefault = weightDefault;
	// msdfgen'in bitmap'inde ilk satır en alttadır; GPU'ya yukarıdan aşağı.
	font->pixels.resize(static_cast<size_t>(width) * height * 4);
	const size_t rowBytes = static_cast<size_t>(width) * 4;
	for (int row = 0; row < height; ++row)
		std::memcpy(font->pixels.data() + static_cast<size_t>(row) * rowBytes, bitmap(0, height - 1 - row), rowBytes);

	const float invWidth = 1.0f / static_cast<float>(width), invHeight = 1.0f / static_cast<float>(height);
	std::unordered_map<int, std::vector<uint32_t>> codepointsOfIndex;
	font->glyphs.reserve(glyphs.size());
	for (const msdf_atlas::GlyphGeometry& glyph : glyphs) {
		FontGlyph out;
		out.codepoint = glyph.getCodepoint();
		out.advance = static_cast<float>(glyph.getAdvance());
		if (!glyph.isWhitespace()) {
			double l = 0, b = 0, r = 0, t = 0;
			glyph.getQuadPlaneBounds(l, b, r, t);
			out.left = static_cast<float>(l);
			out.bottom = static_cast<float>(b);
			out.right = static_cast<float>(r);
			out.top = static_cast<float>(t);
			glyph.getQuadAtlasBounds(l, b, r, t);
			out.u0 = static_cast<float>(l) * invWidth;
			out.u1 = static_cast<float>(r) * invWidth;
			out.v0 = (static_cast<float>(height) - static_cast<float>(t)) * invHeight;
			out.v1 = (static_cast<float>(height) - static_cast<float>(b)) * invHeight;
		}
		codepointsOfIndex[glyph.getIndex()].push_back(out.codepoint);
		font->glyphs.push_back(out);
	}
	std::sort(font->glyphs.begin(), font->glyphs.end(), [](const FontGlyph& a, const FontGlyph& b) { return a.codepoint < b.codepoint; });

	// Kerning çiftleri glif numarasıyla gelir: harflere çevrilir.
	for (const auto& [pair, value] : geometry.getKerning()) {
		const auto first = codepointsOfIndex.find(pair.first);
		const auto second = codepointsOfIndex.find(pair.second);
		if (first == codepointsOfIndex.end() || second == codepointsOfIndex.end())
			continue;
		for (const uint32_t a : first->second)
			for (const uint32_t b : second->second)
				font->kerning.push_back({ (static_cast<uint64_t>(a) << 32) | b, static_cast<float>(value) });
	}
	std::sort(font->kerning.begin(), font->kerning.end(), [](const FontKerningPair& a, const FontKerningPair& b) { return a.key < b.key; });
	return font;
}

std::shared_ptr<FontData> FontAtlas::import(const std::filesystem::path& source, const std::filesystem::path& cacheFile, std::string* error,
	bool* fromCache, float weight) {
	CATALYST_PROFILE_FUNCTION();
	if (fromCache)
		*fromCache = false;
	std::optional<SourceStamp> stamp = stampOf(source);
	if (stamp)
		stamp->weight = std::max(weight, 0.0f);
	if (!stamp) {
		if (error)
			*error = "dosya bulunamadı";
		return nullptr;
	}
	if (!cacheFile.empty()) {
		if (std::shared_ptr<FontData> cached = readCache(cacheFile, *stamp)) {
			if (fromCache)
				*fromCache = true;
			return cached;
		}
	}
	std::ifstream file(source, std::ios::binary);
	if (!file) {
		if (error)
			*error = "dosya açılamadı";
		return nullptr;
	}
	const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	const auto start = std::chrono::steady_clock::now();
	std::shared_ptr<FontData> font = generate(bytes, error, {}, weight);
	if (font)
		CATALYST_CORE_INFO("Yazı tipi atlası oluşturuldu: {0} ({1} harf, {2}x{3}, {4} ms)", source.filename().string(), font->glyphs.size(),
			font->atlasWidth, font->atlasHeight, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
	if (font && !cacheFile.empty() && !writeCache(cacheFile, *stamp, *font))
		CATALYST_CORE_WARN("Yazı tipi önbelleği yazılamadı: {0}", cacheFile.string());
	return font;
}
