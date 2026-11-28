#include <doctest/doctest.h>
#include "RHI/RHITypes.h"
#include "UI/ImGuiTextures.h"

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
