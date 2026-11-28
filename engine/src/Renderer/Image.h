#pragma once
#include "Core/Base.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Catalyst {
	enum class ImageFormat : uint8_t {
		RGBA8,		// 4 x 8 bit (PNG, JPG, TGA, BMP)
		RGBA32F		// 4 x 32 bit float (HDR)
	};

	// CPU'daki bir görüntü (stb_image ile çözülür). Satırlar üstten alta: 0. satır görüntünün üstü
	// (RHI'nin texture sözleşmesiyle aynı; glTF UV'leri de bu düzene göredir, çevirme gerekmez).
	struct CATALYST_API Image {
		uint32_t width = 0;
		uint32_t height = 0;
		ImageFormat format = ImageFormat::RGBA8;
		std::vector<std::byte> pixels;

		bool isValid() const { return width > 0 && height > 0 && !pixels.empty(); }
		uint32_t getPixelSize() const { return format == ImageFormat::RGBA8 ? 4u : 16u; }

		// PNG/JPG/TGA/BMP -> RGBA8, HDR -> RGBA32F. Başarısızsa nullopt (error doldurulur).
		static std::optional<Image> loadFromFile(const std::filesystem::path& path, std::string* error = nullptr);
		static std::optional<Image> loadFromMemory(std::span<const std::byte> data, std::string* error = nullptr);

		static Image createSolid(uint32_t width, uint32_t height, glm::u8vec4 color);
		// cells x cells kareli desen (ör. "missing texture": magenta/siyah).
		static Image createCheckerboard(uint32_t size, uint32_t cells, glm::u8vec4 first, glm::u8vec4 second);
	};
}
