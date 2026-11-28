#include <doctest/doctest.h>
#include "Renderer/Image.h"
#include "Renderer/TextureLoader.h"

#include <array>
#include <cstring>
#include <string>

using namespace Catalyst;

namespace {
	// 2x2 RGBA PNG: kırmızı, yeşil / mavi, yarı saydam beyaz (satırlar üstten alta).
	constexpr std::array<unsigned char, 77> TinyPng = {
		0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02,
		0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xB6, 0x0D, 0x24, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44, 0x41,
		0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x1F, 0x0C, 0x19, 0x18, 0xFE, 0x83, 0x40, 0x03, 0x00, 0x49, 0x49, 0x09,
		0x78, 0x9C, 0x3D, 0x3C, 0xBE, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
	};

	glm::u8vec4 pixelAt(const Image& image, uint32_t x, uint32_t y) {
		glm::u8vec4 pixel;
		std::memcpy(&pixel, image.pixels.data() + (static_cast<size_t>(y) * image.width + x) * 4, 4);
		return pixel;
	}
}

TEST_SUITE("Image") {
	TEST_CASE("PNG çözülür; 0. satır görüntünün üstüdür") {
		std::string error;
		const auto image = Image::loadFromMemory(std::as_bytes(std::span(TinyPng)), &error);
		INFO(error);
		REQUIRE(image.has_value());
		CHECK(image->width == 2);
		CHECK(image->height == 2);
		CHECK(image->format == ImageFormat::RGBA8);
		CHECK(image->pixels.size() == 16);
		CHECK(pixelAt(*image, 0, 0) == glm::u8vec4(255, 0, 0, 255));
		CHECK(pixelAt(*image, 1, 0) == glm::u8vec4(0, 255, 0, 255));
		CHECK(pixelAt(*image, 0, 1) == glm::u8vec4(0, 0, 255, 255));
		CHECK(pixelAt(*image, 1, 1) == glm::u8vec4(255, 255, 255, 128));
	}

	TEST_CASE("HDR float olarak çözülür") {
		// Radiance .hdr: 1x1, RGBE (128, 64, 32, 129) = (1.0, 0.5, 0.25)
		std::string hdr = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 1\n";
		hdr += std::string({ static_cast<char>(128), static_cast<char>(64), static_cast<char>(32), static_cast<char>(129) });
		const auto image = Image::loadFromMemory(std::as_bytes(std::span(hdr)));
		REQUIRE(image.has_value());
		CHECK(image->format == ImageFormat::RGBA32F);
		CHECK(image->getPixelSize() == 16);
		float rgba[4];
		std::memcpy(rgba, image->pixels.data(), sizeof(rgba));
		CHECK(rgba[0] == doctest::Approx(1.0f));
		CHECK(rgba[1] == doctest::Approx(0.5f));
		CHECK(rgba[2] == doctest::Approx(0.25f));
		CHECK(rgba[3] == doctest::Approx(1.0f));
	}

	TEST_CASE("bozuk veri hata döner, çökmez") {
		const std::array<unsigned char, 8> garbage = { 1, 2, 3, 4, 5, 6, 7, 8 };
		std::string error;
		CHECK_FALSE(Image::loadFromMemory(std::as_bytes(std::span(garbage)), &error).has_value());
		CHECK_FALSE(error.empty());
		CHECK_FALSE(Image::loadFromMemory({}).has_value());
		CHECK_FALSE(Image::loadFromFile("yok/olmayan.png").has_value());
	}

	TEST_CASE("damalı desen ve missing texture") {
		const Image checker = Image::createCheckerboard(8, 2, { 255, 0, 0, 255 }, { 0, 0, 255, 255 });
		CHECK(checker.width == 8);
		CHECK(pixelAt(checker, 0, 0) == glm::u8vec4(255, 0, 0, 255));
		CHECK(pixelAt(checker, 4, 0) == glm::u8vec4(0, 0, 255, 255));
		CHECK(pixelAt(checker, 4, 4) == glm::u8vec4(255, 0, 0, 255));

		const Image missing = TextureLoader::createMissingImage();
		REQUIRE(missing.isValid());
		CHECK(pixelAt(missing, 0, 0) == glm::u8vec4(255, 0, 255, 255));	// magenta
		CHECK(pixelAt(missing, 8, 0) == glm::u8vec4(0, 0, 0, 255));		// siyah
	}
}
