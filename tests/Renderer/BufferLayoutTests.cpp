#include <doctest/doctest.h>
#include "Renderer/Buffer.h"

using namespace Catalyst;

TEST_SUITE("BufferLayout") {
	TEST_CASE("ShaderDataTypeSize bayt cinsinden boyutları verir") {
		CHECK(ShaderDataTypeSize(ShaderDataType::Float) == 4);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float2) == 8);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float3) == 12);
		CHECK(ShaderDataTypeSize(ShaderDataType::Float4) == 16);
		CHECK(ShaderDataTypeSize(ShaderDataType::Mat3) == 36);
		CHECK(ShaderDataTypeSize(ShaderDataType::Mat4) == 64);
		CHECK(ShaderDataTypeSize(ShaderDataType::Int) == 4);
		CHECK(ShaderDataTypeSize(ShaderDataType::Int4) == 16);
		CHECK(ShaderDataTypeSize(ShaderDataType::Bool) == 1);
		CHECK(ShaderDataTypeSize(ShaderDataType::None) == 0);
	}

	TEST_CASE("BufferElement bileşen sayısı") {
		CHECK(BufferElement(ShaderDataType::Float3, "a").getComponentCount() == 3);
		CHECK(BufferElement(ShaderDataType::Int2, "a").getComponentCount() == 2);
		CHECK(BufferElement(ShaderDataType::Mat3, "a").getComponentCount() == 9);
		CHECK(BufferElement(ShaderDataType::Mat4, "a").getComponentCount() == 16);
	}

	TEST_CASE("boş layout'un stride'ı 0'dır") {
		BufferLayout layout;
		CHECK(layout.getStride() == 0);
		CHECK(layout.getElements().empty());
	}

	TEST_CASE("offset'ler sırayla birikir, stride toplam boyuttur") {
		BufferLayout layout = {
			{ ShaderDataType::Float3, "a_Position" },
			{ ShaderDataType::Float4, "a_Color" },
			{ ShaderDataType::Float2, "a_TexCoord" },
		};

		const auto& elements = layout.getElements();
		REQUIRE(elements.size() == 3);
		CHECK(elements[0].offset == 0);
		CHECK(elements[1].offset == 12);
		CHECK(elements[2].offset == 28);
		CHECK(layout.getStride() == 36);
	}

	TEST_CASE("eleman adı, tipi ve normalized bayrağı korunur") {
		BufferLayout layout = {
			{ ShaderDataType::Float3, "a_Position" },
			{ ShaderDataType::Int, "a_EntityID" },
			{ ShaderDataType::Float4, "a_Color", true },
		};

		const auto& elements = layout.getElements();
		REQUIRE(elements.size() == 3);
		CHECK(elements[0].name == "a_Position");
		CHECK(elements[1].type == ShaderDataType::Int);
		CHECK(elements[1].size == 4);
		CHECK_FALSE(elements[0].normalized);
		CHECK(elements[2].normalized);
		CHECK(layout.getStride() == 12 + 4 + 16);
	}
}
