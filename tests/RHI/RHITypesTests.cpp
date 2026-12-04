#include <doctest/doctest.h>
#include "RHI/RHITypes.h"
#include "UI/ImGuiTextures.h"

#include <ostream>
#include <string_view>

using namespace Catalyst;
using namespace Catalyst::RHI;

TEST_SUITE("RHITypes") {
	TEST_CASE("mip zinciri uzunluğu") {
		CHECK(calculateMipLevels(1, 1) == 1);
		CHECK(calculateMipLevels(2, 1) == 2);
		CHECK(calculateMipLevels(256, 256) == 9);
		CHECK(calculateMipLevels(2048, 512) == 12);
		CHECK(calculateMipLevels(300, 7) == 9);	// 300 -> 150 -> 75 -> 37 -> 18 -> 9 -> 4 -> 2 -> 1
	}

	TEST_CASE("format bilgileri") {
		CHECK(getFormatSize(Format::R8G8B8A8_SRGB) == 4);
		CHECK(getFormatSize(Format::R16G16B16A16_Float) == 8);
		CHECK(getFormatSize(Format::R32G32B32A32_Float) == 16);
		CHECK(getFormatSize(Format::Unknown) == 0);
		CHECK(isDepthFormat(Format::D32_Float));
		CHECK_FALSE(isDepthFormat(Format::R32_Float));
		CHECK(hasStencil(Format::D24_UNorm_S8_UInt));
		CHECK_FALSE(hasStencil(Format::D32_Float));
		CHECK(isSRGBFormat(Format::B8G8R8A8_SRGB));
		CHECK_FALSE(isSRGBFormat(Format::R8G8B8A8_UNorm));

		// Paketli ve yarım hassasiyetli formatlar
		CHECK(getFormatSize(Format::R10G10B10A2_UNorm) == 4);
		CHECK(getFormatSize(Format::R11G11B10_Float) == 4);
		CHECK(getFormatSize(Format::R16_Float) == 2);
		CHECK(getFormatSize(Format::R16G16_Float) == 4);
		CHECK(getFormatSize(Format::D16_UNorm) == 2);
		CHECK(isDepthFormat(Format::D16_UNorm));
		CHECK_FALSE(hasStencil(Format::D16_UNorm));
		CHECK_FALSE(isDepthFormat(Format::R11G11B10_Float));
	}

	TEST_CASE("format adları") {
		CHECK(std::string_view(getFormatName(Format::R16G16B16A16_Float)) == "R16G16B16A16_Float");
		CHECK(std::string_view(getFormatName(Format::R11G11B10_Float)) == "R11G11B10_Float");
		CHECK(std::string_view(getFormatName(Format::D16_UNorm)) == "D16_UNorm");
		CHECK(std::string_view(getFormatName(Format::Unknown)) == "Unknown");
		// Her formatın bir adı var (yeni format eklenip ad unutulursa "?" döner).
		for (uint32_t i = 0; i <= static_cast<uint32_t>(Format::SwapchainDepth); ++i)
			CHECK(std::string_view(getFormatName(static_cast<Format>(i))) != "?");
	}

	TEST_CASE("mip zinciri 3D texture'da derinliği de sayar") {
		CHECK(calculateMipLevels(16, 16, 64) == 7);
		CHECK(calculateMipLevels(64, 8, 1) == 7);
		CHECK(mipSize(64, 3) == 8);
		CHECK(mipSize(5, 4) == 1);
	}

	TEST_CASE("dinlenme durumu kullanıma göre") {
		CHECK(getRestingState({ .usage = TextureUsage::Sampled | TextureUsage::ColorAttachment }) == ResourceState::ShaderRead);
		CHECK(getRestingState({ .usage = TextureUsage::Sampled | TextureUsage::Storage }) == ResourceState::ShaderRead);
		CHECK(getRestingState({ .usage = TextureUsage::Storage }) == ResourceState::StorageReadWrite);
		CHECK(getRestingState({ .format = Format::D32_Float, .usage = TextureUsage::DepthStencilAttachment }) == ResourceState::DepthAttachment);
		CHECK(getRestingState({ .usage = TextureUsage::ColorAttachment }) == ResourceState::ColorAttachment);
	}

	TEST_CASE("swapchain format yer tutucuları") {
		CHECK(isSwapchainPlaceholder(Format::SwapchainColor));
		CHECK(isSwapchainPlaceholder(Format::SwapchainDepth));
		CHECK_FALSE(isSwapchainPlaceholder(Format::R8G8B8A8_UNorm));
		CHECK_FALSE(isSwapchainPlaceholder(Format::Unknown));
		CHECK(isDepthFormat(Format::SwapchainDepth));
		CHECK_FALSE(isDepthFormat(Format::SwapchainColor));
		CHECK(getFormatSize(Format::SwapchainColor) == 0);	// texture formatı değiller
		CHECK(getFormatSize(Format::SwapchainDepth) == 0);
	}

	TEST_CASE("texture bölgesinin çözülmesi (kopyalar ve updateTexture)") {
		const TextureDesc desc{ .width = 100, .height = 40, .mipLevels = 3 };
		TextureRegion whole;
		REQUIRE(resolveTextureRegion(desc, 0, whole));
		CHECK(whole.width == 100);
		CHECK(whole.height == 40);

		TextureRegion mip2;
		REQUIRE(resolveTextureRegion(desc, 2, mip2));	// 100x40 -> 50x20 -> 25x10
		CHECK(mip2.width == 25);
		CHECK(mip2.height == 10);

		TextureRegion inside{ 10, 5, 20, 5 };
		CHECK(resolveTextureRegion(desc, 1, inside));	// 50x20 içinde
		CHECK(inside.width == 20);

		TextureRegion overflow{ 40, 0, 20, 5 };
		CHECK_FALSE(resolveTextureRegion(desc, 1, overflow));	// 40 + 20 > 50
		TextureRegion noMip;
		CHECK_FALSE(resolveTextureRegion(desc, 3, noMip));

		// En küçük seviye 1 pikselin altına inmez.
		const TextureDesc thin{ .width = 8, .height = 1, .mipLevels = 4 };
		TextureRegion last;
		REQUIRE(resolveTextureRegion(thin, 3, last));
		CHECK(last.width == 1);
		CHECK(last.height == 1);
	}

	TEST_CASE("texture bölgesi: dizi katmanları ve 3D dilimler") {
		// Dizi: z/depth katmanlardır ve mip'le küçülmez.
		const TextureDesc array{ .width = 32, .height = 32, .mipLevels = 2, .dimension = TextureDimension::Texture2DArray, .arrayLayers = 4 };
		TextureRegion all;
		REQUIRE(resolveTextureRegion(array, 1, all));
		CHECK(all.width == 16);
		CHECK(all.z == 0);
		CHECK(all.depth == 4);
		TextureRegion layer2{ .z = 2, .depth = 1 };
		REQUIRE(resolveTextureRegion(array, 1, layer2));
		CHECK(layer2.width == 16);	// genişlik 0: seviyenin tamamı
		CHECK(layer2.z == 2);
		CHECK(layer2.depth == 1);
		TextureRegion pastEnd{ .z = 3, .depth = 2 };
		CHECK_FALSE(resolveTextureRegion(array, 0, pastEnd));

		// Küp: 6 katman.
		const TextureDesc cube{ .width = 8, .height = 8, .dimension = TextureDimension::TextureCube, .arrayLayers = 6 };
		TextureRegion faces;
		REQUIRE(resolveTextureRegion(cube, 0, faces));
		CHECK(faces.depth == 6);

		// 3D: dilim sayısı mip'le küçülür.
		const TextureDesc volume{ .width = 8, .height = 8, .mipLevels = 3, .dimension = TextureDimension::Texture3D, .depth = 16 };
		TextureRegion mip0, mip2;
		REQUIRE(resolveTextureRegion(volume, 0, mip0));
		CHECK(mip0.depth == 16);
		REQUIRE(resolveTextureRegion(volume, 2, mip2));
		CHECK(mip2.width == 2);
		CHECK(mip2.depth == 4);
		TextureRegion slices{ .z = 3, .depth = 2 };
		CHECK_FALSE(resolveTextureRegion(volume, 2, slices));	// 3 + 2 > 4

		// 2D texture'da tek katman var.
		const TextureDesc flat{ .width = 4, .height = 4 };
		TextureRegion second{ .z = 1, .depth = 1 };
		CHECK_FALSE(resolveTextureRegion(flat, 0, second));
	}

	TEST_CASE("bayrak operatörleri") {
		const TextureUsage usage = TextureUsage::Sampled | TextureUsage::ColorAttachment;
		CHECK(hasFlag(usage, TextureUsage::Sampled));
		CHECK(hasFlag(usage, TextureUsage::ColorAttachment));
		CHECK_FALSE(hasFlag(usage, TextureUsage::DepthStencilAttachment));
		ShaderStage stages = ShaderStage::Vertex;
		stages |= ShaderStage::Fragment;
		CHECK(hasFlag(stages, ShaderStage::Fragment));
		CHECK((BufferUsage::Vertex | BufferUsage::Index) != BufferUsage::None);
	}

	TEST_CASE("ImTextureID <-> TextureHandle (0 geçersiz kalır)") {
		const TextureHandle first{ 0, 0 };	// ilk texture: index 0, generation 0 -> yine de 0 olmamalı
		CHECK(UI::toImTextureID(first) != ImTextureID_Invalid);
		CHECK(UI::fromImTextureID(UI::toImTextureID(first)) == first);
		const TextureHandle reused{ 41, 7 };
		CHECK(UI::fromImTextureID(UI::toImTextureID(reused)) == reused);
		CHECK(UI::toImTextureID(TextureHandle{}) == ImTextureID_Invalid);
		CHECK_FALSE(UI::fromImTextureID(ImTextureID_Invalid).isValid());
	}
}
