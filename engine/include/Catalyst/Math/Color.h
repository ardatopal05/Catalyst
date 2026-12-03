#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/Math/Formatting.h"
#include "Catalyst/Math/Mathf.h"

#include <cstdint>

namespace Catalyst {
	// RGBA renk, bileşenler 0..1. Renk seçicilerde görünen (sRGB) değerdir; motor aydınlatma için kendisi çevirir,
	// kullanıcının renk uzaylarıyla uğraşması gerekmez. a: opaklık (1 tamamen opak).
	struct Color {
		// Sınıfın tamamı dışa açılmaz (başlıktaki inline/constexpr üyeler her modülde derlenir); yalnızca motorda
		// tanımlı fonksiyonlar CATALYST_API ile.
		float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;

		constexpr Color() = default;
		constexpr Color(float redValue, float greenValue, float blueValue, float alphaValue = 1.0f) : r(redValue), g(greenValue), b(blueValue), a(alphaValue) {}

		// Hazır renkler (DLL'den dışa açılan sınıfta her biri ayrı bildirilmeli).
		static const Color white;
		static const Color black;
		static const Color gray;
		static const Color red;
		static const Color green;
		static const Color blue;
		static const Color yellow;
		static const Color cyan;
		static const Color magenta;
		static const Color orange;
		static const Color clear;

		// 0xRRGGBB (ör. Color::fromHex(0xFF8800)); alfa 1.
		static constexpr Color fromHex(uint32_t rgb) {
			return { static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
				static_cast<float>(rgb & 0xFF) / 255.0f, 1.0f };
		}
		// 0..255 bileşenler.
		static constexpr Color fromBytes(uint8_t redValue, uint8_t greenValue, uint8_t blueValue, uint8_t alphaValue = 255) {
			return { redValue / 255.0f, greenValue / 255.0f, blueValue / 255.0f, alphaValue / 255.0f };
		}
		// Ton (derece, 0..360), doygunluk ve parlaklık (0..1).
		CATALYST_API static Color fromHSV(float hueDegrees, float saturation, float value, float alpha = 1.0f);
		static constexpr Color lerp(const Color& from, const Color& to, float t) {
			const float s = Mathf::clamp01(t);
			return { from.r + (to.r - from.r) * s, from.g + (to.g - from.g) * s, from.b + (to.b - from.b) * s, from.a + (to.a - from.a) * s };
		}

		// Aynı rengin farklı opaklıkta hali.
		constexpr Color withAlpha(float alpha) const { return { r, g, b, alpha }; }
		// Işığın gerçek fiziksel değeri (linear renk uzayı). Motorun iç hesapları için; kullanıcı genelde gerekmez.
		CATALYST_API Color toLinear() const;

		constexpr Color operator*(const Color& other) const { return { r * other.r, g * other.g, b * other.b, a * other.a }; }
		constexpr Color operator*(float value) const { return { r * value, g * value, b * value, a * value }; }
		constexpr Color operator+(const Color& other) const { return { r + other.r, g + other.g, b + other.b, a + other.a }; }
		constexpr bool operator==(const Color&) const = default;
	};

	inline constexpr Color Color::white{ 1.0f, 1.0f, 1.0f, 1.0f };
	inline constexpr Color Color::black{ 0.0f, 0.0f, 0.0f, 1.0f };
	inline constexpr Color Color::gray{ 0.5f, 0.5f, 0.5f, 1.0f };
	inline constexpr Color Color::red{ 1.0f, 0.0f, 0.0f, 1.0f };
	inline constexpr Color Color::green{ 0.0f, 1.0f, 0.0f, 1.0f };
	inline constexpr Color Color::blue{ 0.0f, 0.0f, 1.0f, 1.0f };
	inline constexpr Color Color::yellow{ 1.0f, 0.92f, 0.016f, 1.0f };	// göze daha hoş gelen, hafif sıcak sarı
	inline constexpr Color Color::cyan{ 0.0f, 1.0f, 1.0f, 1.0f };
	inline constexpr Color Color::magenta{ 1.0f, 0.0f, 1.0f, 1.0f };
	inline constexpr Color Color::orange{ 1.0f, 0.5f, 0.0f, 1.0f };
	inline constexpr Color Color::clear{ 0.0f, 0.0f, 0.0f, 0.0f };
}

template<>
struct std::formatter<Catalyst::Color> : std::formatter<float> {
	auto format(const Catalyst::Color& c, std::format_context& context) const {
		return Catalyst::Detail::formatComponents(static_cast<const std::formatter<float>&>(*this), context, { c.r, c.g, c.b, c.a });
	}
};
