#include "Renderer/TextureLoader.h"
#include "Renderer/Image.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "RHI/RHIDevice.h"

using namespace Catalyst;

RHI::TextureHandle TextureLoader::create(RHI::Device& device, const Image& image, ColorSpace colorSpace, const std::string& name, bool generateMips,
	RHI::RecreatePolicy recreatePolicy) {
	if (!image.isValid()) {
		CATALYST_CORE_ERROR("TextureLoader: '{0}' geçersiz görüntü.", name);
		return {};
	}
	RHI::Format format = RHI::Format::R32G32B32A32_Float;	// HDR görüntüler her zaman linear
	if (image.format == ImageFormat::RGBA8)
		format = colorSpace == ColorSpace::SRGB ? RHI::Format::R8G8B8A8_SRGB : RHI::Format::R8G8B8A8_UNorm;
	return device.createTexture({
		.width = image.width,
		.height = image.height,
		.mipLevels = generateMips ? 0u : 1u,
		.format = format,
		.usage = RHI::TextureUsage::Sampled,
		.recreatePolicy = recreatePolicy,
		.debugName = name,
	}, image.pixels);
}

RHI::TextureHandle TextureLoader::load(RHI::Device& device, std::string_view path, ColorSpace colorSpace, bool* loaded) {
	CATALYST_PROFILE_FUNCTION();
	std::string error;
	std::optional<Image> image = Image::loadFromFile(FileSystem::resolve(path), &error);
	if (loaded)
		*loaded = image.has_value();
	if (!image) {
		CATALYST_CORE_ERROR("Texture yüklenemedi '{0}': {1}", path, error);
		return create(device, createMissingImage(), ColorSpace::SRGB, std::string(path) + " (missing)", false);
	}
	return create(device, *image, colorSpace, std::string(path));
}

Image TextureLoader::createMissingImage() {
	return Image::createCheckerboard(64, 8, { 255, 0, 255, 255 }, { 0, 0, 0, 255 });
}
