#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/UI.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace Catalyst {
	struct FontData;

	struct TextGlyphQuad {
		glm::vec2 min{ 0.0f }, max{ 0.0f };			// dikdörtgenin sol üstüne göre (UI pikseli, +Y aşağı)
		glm::vec2 uvMin{ 0.0f }, uvMax{ 0.0f };
	};

	struct TextLayoutSettings {
		float fontSize = 36.0f;
		glm::vec2 boxSize{ 0.0f };		// yazının yerleştiği dikdörtgen
		TextAlignment alignment = TextAlignment::Left;
		TextVerticalAlignment verticalAlignment = TextVerticalAlignment::Top;
		bool wrap = true;
		float lineSpacing = 1.0f;
	};

	struct TextLayoutResult {
		std::vector<TextGlyphQuad> quads;
		glm::vec2 size{ 0.0f };			// yazının kapladığı alan (en geniş satır x satırların yüksekliği)
		uint32_t lineCount = 0;
	};

	// UTF-8 metni kod noktalarına çevirir (bozuk baytlar U+FFFD).
	CATALYST_API void decodeUtf8(std::string_view text, std::vector<uint32_t>& out);

	// Yazıyı dikdörtgene yerleştirir: satır sonları (\n), kelime kaydırma (wrap; tek başına sığmayan kelime harf harf
	// bölünür), yatay ve dikey hizalama, kerning. Atlasta olmayan harfler '?' ile çizilir.
	CATALYST_API void layoutText(const FontData& font, std::string_view text, const TextLayoutSettings& settings, TextLayoutResult& out);
}
