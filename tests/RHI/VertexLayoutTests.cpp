#include <doctest/doctest.h>
#include "RHI/VertexLayout.h"

using namespace Catalyst::RHI;

TEST_SUITE("VertexLayout") {
	TEST_CASE("ShaderDataTypeSize bayt cinsinden boyutları verir") {
		CHECK(ShaderDataTypeSize(ShaderDataType::Float) == 4);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float2) == 8);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float3) == 12);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float4) == 16);
		CHECK(ShaderDataTypeSize(ShaderDataType::Mat3) == 36);
		CHECK(ShaderDataTypeSize(ShaderDataType::Mat4) == 64);
		CHECK(ShaderDataTypeSize(ShaderDataType::Int) == 4);
		CHECK(ShaderDataTypeSize(ShaderDataType::UInt4) == 16);
		CHECK(ShaderDataTypeSize(ShaderDataType::None) == 0);
	}

	TEST_CASE("bileşen ve konum (location) sayısı") {
		CHECK(VertexElement(ShaderDataType::Float3, "a").getComponentCount() == 3);
		CHECK(VertexElement(ShaderDataType::Int2, "a").getComponentCount() == 2);
		// Matrisler sütun başına bir konum kaplar; bileşen sayısı bir sütunun boyudur.
		CHECK(VertexElement(ShaderDataType::Mat3, "a").getComponentCount() == 3);
		CHECK(VertexElement(ShaderDataType::Mat3, "a").getLocationCount() == 3);
		CHECK(VertexElement(ShaderDataType::Mat4, "a").getLocationCount() == 4);
		CHECK(VertexElement(ShaderDataType::Float4, "a").getLocationCount() == 1);
	}

	TEST_CASE("tamsayı tipleri ayırt edilir (GL'de I-format, Vulkan'da SINT/UINT formatları)") {
		CHECK(ShaderDataTypeIsInteger(ShaderDataType::Int));
		CHECK(ShaderDataTypeIsInteger(ShaderDataType::UInt3));
		CHECK_FALSE(ShaderDataTypeIsInteger(ShaderDataType::Float4));
		CHECK_FALSE(ShaderDataTypeIsInteger(ShaderDataType::Mat4));
	}

	TEST_CASE("boş layout'un stride'ı 0'dır") {
		VertexLayout layout;
		CHECK(layout.getStride() == 0);
		CHECK(layout.getElements().empty());
		CHECK(layout.getInputRate() == VertexInputRate::PerVertex);
	}

	TEST_CASE("offset'ler sırayla birikir, stride toplam boyuttur") {
		VertexLayout layout = {
			{ ShaderDataType::Float3, "POSITION" },
			{ ShaderDataType::Float4, "COLOR" },
			{ ShaderDataType::Float2, "TEXCOORD" },
		};

		const auto& elements = layout.getElements();
		REQUIRE(elements.size() == 3);
		CHECK(elements[0].offset == 0);
		CHECK(elements[1].offset == 12);
		CHECK(elements[2].offset == 28);
		CHECK(layout.getStride() == 36);
	}

	TEST_CASE("eleman adı, tipi, normalized bayrağı ve input rate korunur") {
		VertexLayout layout({
			{ ShaderDataType::Mat4, "INSTANCE_TRANSFORM" },
			{ ShaderDataType::UInt, "ENTITY_ID" },
			{ ShaderDataType::Float4, "COLOR", true },
		}, VertexInputRate::PerInstance);

		const auto& elements = layout.getElements();
		REQUIRE(elements.size() == 3);
		CHECK(elements[0].name == "INSTANCE_TRANSFORM");
		CHECK(elements[1].type == ShaderDataType::UInt);
		CHECK(elements[1].offset == 64);
		CHECK_FALSE(elements[0].normalized);
		CHECK(elements[2].normalized);
		CHECK(layout.getStride() == 64 + 4 + 16);
		CHECK(layout.getInputRate() == VertexInputRate::PerInstance);
	}
}
