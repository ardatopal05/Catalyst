#include "Renderer/Image.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include <stb/stb_image.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>

using namespace Catalyst;

namespace {
	std::optional<Image> decode(const stbi_uc* data, size_t size, std::string* error) {
		if (size > static_cast<size_t>(std::numeric_limits<int>::max())) {
			if (error) *error = "dosya çok büyük";
			return std::nullopt;
		}
		const int length = static_cast<int>(size);
		int width = 0, height = 0, channels = 0;
		Image image;
		if (stbi_is_hdr_from_memory(data, length)) {
			float* pixels = stbi_loadf_from_memory(data, length, &width, &height, &channels, 4);
			if (!pixels) {
				if (error) *error = stbi_failure_reason();
				return std::nullopt;
			}
			image.format = ImageFormat::RGBA32F;
			image.pixels.resize(static_cast<size_t>(width) * height * 16);
			std::memcpy(image.pixels.data(), pixels, image.pixels.size());
			stbi_image_free(pixels);
		}
		else {
			stbi_uc* pixels = stbi_load_from_memory(data, length, &width, &height, &channels, 4);
			if (!pixels) {
				if (error) *error = stbi_failure_reason();
				return std::nullopt;
			}
			image.format = ImageFormat::RGBA8;
			image.pixels.resize(static_cast<size_t>(width) * height * 4);
			std::memcpy(image.pixels.data(), pixels, image.pixels.size());
			stbi_image_free(pixels);
		}
		image.width = static_cast<uint32_t>(width);
		image.height = static_cast<uint32_t>(height);
		return image;
	}
}

std::optional<Image> Image::loadFromFile(const std::filesystem::path& path, std::string* error) {
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file) {
		if (error) *error = "dosya açılamadı";
		return std::nullopt;
	}
	const auto size = static_cast<size_t>(file.tellg());
	std::vector<std::byte> data(size);
	file.seekg(0);
	file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
	if (!file) {
		if (error) *error = "dosya okunamadı";
		return std::nullopt;
	}
	return loadFromMemory(data, error);
}

std::optional<Image> Image::loadFromMemory(std::span<const std::byte> data, std::string* error) {
	if (data.empty()) {
		if (error) *error = "veri boş";
		return std::nullopt;
	}
	return decode(reinterpret_cast<const stbi_uc*>(data.data()), data.size(), error);
}

Image Image::createSolid(uint32_t width, uint32_t height, glm::u8vec4 color) {
	Image image;
	image.width = width;
	image.height = height;
	image.pixels.resize(static_cast<size_t>(width) * height * 4);
	for (size_t i = 0; i < image.pixels.size(); i += 4)
		std::memcpy(image.pixels.data() + i, &color, 4);
	return image;
}

Image Image::createCheckerboard(uint32_t size, uint32_t cells, glm::u8vec4 first, glm::u8vec4 second) {
	Image image;
	image.width = size;
	image.height = size;
	image.pixels.resize(static_cast<size_t>(size) * size * 4);
	const uint32_t cellSize = std::max(size / std::max(cells, 1u), 1u);
	for (uint32_t y = 0; y < size; ++y) {
		for (uint32_t x = 0; x < size; ++x) {
			const bool odd = ((x / cellSize) + (y / cellSize)) % 2 != 0;
			std::memcpy(image.pixels.data() + (static_cast<size_t>(y) * size + x) * 4, odd ? &second : &first, 4);
		}
	}
	return image;
}
