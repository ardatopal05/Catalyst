#include "GameUI/TextLayout.h"
#include "GameUI/FontAtlas.h"

#include <algorithm>

using namespace Catalyst;

namespace {
	constexpr uint32_t Replacement = 0xFFFD;

	struct Line {
		size_t begin = 0, end = 0;	// [begin, end) kod noktaları
		float width = 0.0f;
	};

	const FontGlyph* glyphOf(const FontData& font, uint32_t codepoint) {
		if (const FontGlyph* glyph = font.findGlyph(codepoint))
			return glyph;
		if (const FontGlyph* glyph = font.findGlyph('?'))
			return glyph;
		return nullptr;
	}

	bool isSpace(uint32_t codepoint) {
		return codepoint == ' ' || codepoint == 0xA0;
	}

	// [begin, end) aralığının genişliği; sondaki boşluklar sayılmaz.
	float measure(const FontData& font, const std::vector<uint32_t>& text, size_t begin, size_t end, float scale) {
		while (end > begin && isSpace(text[end - 1]))
			--end;
		float pen = 0.0f;
		for (size_t i = begin; i < end; ++i) {
			const FontGlyph* glyph = glyphOf(font, text[i]);
			if (!glyph)
				continue;
			if (i > begin)
				pen += font.getKerning(text[i - 1], text[i]) * scale;
			pen += glyph->advance * scale;
		}
		return pen;
	}
}

void Catalyst::decodeUtf8(std::string_view text, std::vector<uint32_t>& out) {
	out.clear();
	out.reserve(text.size());
	const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
	const size_t size = text.size();
	for (size_t i = 0; i < size;) {
		const unsigned char lead = bytes[i];
		uint32_t codepoint = 0;
		size_t length = 0;
		if (lead < 0x80) {
			codepoint = lead;
			length = 1;
		}
		else if ((lead & 0xE0) == 0xC0) {
			codepoint = lead & 0x1F;
			length = 2;
		}
		else if ((lead & 0xF0) == 0xE0) {
			codepoint = lead & 0x0F;
			length = 3;
		}
		else if ((lead & 0xF8) == 0xF0) {
			codepoint = lead & 0x07;
			length = 4;
		}
		else {
			out.push_back(Replacement);
			++i;
			continue;
		}
		if (i + length > size) {
			out.push_back(Replacement);
			break;
		}
		bool valid = true;
		for (size_t k = 1; k < length; ++k) {
			if ((bytes[i + k] & 0xC0) != 0x80) {
				valid = false;
				break;
			}
			codepoint = (codepoint << 6) | (bytes[i + k] & 0x3F);
		}
		if (!valid) {
			out.push_back(Replacement);
			++i;
			continue;
		}
		out.push_back(codepoint);
		i += length;
	}
}

void Catalyst::layoutText(const FontData& font, std::string_view text, const TextLayoutSettings& settings, TextLayoutResult& out) {
	out.quads.clear();
	out.size = glm::vec2(0.0f);
	out.lineCount = 0;
	const float scale = std::max(settings.fontSize, 0.0f);
	if (text.empty() || scale <= 0.0f)
		return;

	std::vector<uint32_t> codepoints;
	decodeUtf8(text, codepoints);
	// Sekme dört boşluk; \r yok sayılır.
	std::vector<uint32_t> cleaned;
	cleaned.reserve(codepoints.size());
	for (const uint32_t codepoint : codepoints) {
		if (codepoint == '\r')
			continue;
		if (codepoint == '\t')
			cleaned.insert(cleaned.end(), 4, ' ');
		else
			cleaned.push_back(codepoint);
	}

	// Satırlara böl.
	std::vector<Line> lines;
	const float maxWidth = settings.boxSize.x;
	const bool wrap = settings.wrap && maxWidth > 0.0f;
	size_t lineStart = 0;
	size_t lastBreak = SIZE_MAX;	// son boşluk (kelime kaydırma noktası)
	float pen = 0.0f;
	for (size_t i = 0; i <= cleaned.size(); ++i) {
		if (i == cleaned.size() || cleaned[i] == '\n') {
			lines.push_back({ lineStart, i, measure(font, cleaned, lineStart, i, scale) });
			lineStart = i + 1;
			lastBreak = SIZE_MAX;
			pen = 0.0f;
			continue;
		}
		const uint32_t codepoint = cleaned[i];
		const FontGlyph* glyph = glyphOf(font, codepoint);
		float advance = glyph ? glyph->advance * scale : 0.0f;
		if (i > lineStart)
			advance += font.getKerning(cleaned[i - 1], codepoint) * scale;
		if (wrap && !isSpace(codepoint) && i > lineStart && pen + advance > maxWidth + 0.01f) {
			// Sığmadı: son boşluktan (yoksa bu harften) yeni satır.
			size_t end = i, next = i;
			if (lastBreak != SIZE_MAX && lastBreak > lineStart) {
				end = lastBreak;
				next = lastBreak + 1;
			}
			lines.push_back({ lineStart, end, measure(font, cleaned, lineStart, end, scale) });
			lineStart = next;
			lastBreak = SIZE_MAX;
			pen = measure(font, cleaned, lineStart, i, scale);
			advance = glyph ? glyph->advance * scale : 0.0f;
			if (i > lineStart)
				advance += font.getKerning(cleaned[i - 1], codepoint) * scale;
		}
		if (isSpace(codepoint))
			lastBreak = i;
		pen += advance;
	}

	const float lineHeight = font.lineHeight * scale * std::max(settings.lineSpacing, 0.0f);
	const float ascender = font.ascender * scale;
	const float textHeight = static_cast<float>(lines.size() - 1) * lineHeight + (font.ascender - font.descender) * scale;
	float top = 0.0f;
	if (settings.verticalAlignment == TextVerticalAlignment::Middle)
		top = (settings.boxSize.y - textHeight) * 0.5f;
	else if (settings.verticalAlignment == TextVerticalAlignment::Bottom)
		top = settings.boxSize.y - textHeight;

	float widest = 0.0f;
	for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
		const Line& line = lines[lineIndex];
		widest = std::max(widest, line.width);
		float x = 0.0f;
		if (settings.alignment == TextAlignment::Center)
			x = (settings.boxSize.x - line.width) * 0.5f;
		else if (settings.alignment == TextAlignment::Right)
			x = settings.boxSize.x - line.width;
		const float baseline = top + ascender + static_cast<float>(lineIndex) * lineHeight;
		for (size_t i = line.begin; i < line.end; ++i) {
			const FontGlyph* glyph = glyphOf(font, cleaned[i]);
			if (!glyph)
				continue;
			if (i > line.begin)
				x += font.getKerning(cleaned[i - 1], cleaned[i]) * scale;
			if (glyph->hasShape()) {
				TextGlyphQuad quad;
				quad.min = { x + glyph->left * scale, baseline - glyph->top * scale };
				quad.max = { x + glyph->right * scale, baseline - glyph->bottom * scale };
				quad.uvMin = { glyph->u0, glyph->v0 };
				quad.uvMax = { glyph->u1, glyph->v1 };
				out.quads.push_back(quad);
			}
			x += glyph->advance * scale;
		}
	}
	out.size = { widest, textHeight };
	out.lineCount = static_cast<uint32_t>(lines.size());
}
