#pragma once
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace Catalyst::RHI {
	enum class ShaderDataType : uint8_t {
		None = 0, Float, Float2, Float3, Float4, Mat3, Mat4, Int, Int2, Int3, Int4, UInt, UInt2, UInt3, UInt4,
		UByte4Norm	// 4 x 8 bit işaretsiz, shader'da [0, 1] aralığında float4 (ör. RGBA8 vertex rengi)
	};

	constexpr uint32_t ShaderDataTypeSize(ShaderDataType type) {
		switch (type) {
		case ShaderDataType::Float:  return 4;
		case ShaderDataType::Float2: return 4 * 2;
		case ShaderDataType::Float3: return 4 * 3;
		case ShaderDataType::Float4: return 4 * 4;
		case ShaderDataType::Mat3:   return 4 * 3 * 3;
		case ShaderDataType::Mat4:   return 4 * 4 * 4;
		case ShaderDataType::Int:    case ShaderDataType::UInt:  return 4;
		case ShaderDataType::Int2:   case ShaderDataType::UInt2: return 4 * 2;
		case ShaderDataType::Int3:   case ShaderDataType::UInt3: return 4 * 3;
		case ShaderDataType::Int4:   case ShaderDataType::UInt4: return 4 * 4;
		case ShaderDataType::UByte4Norm: return 4;
		case ShaderDataType::None:   break;
		}
		return 0;
	}

	// Bir sütundaki (ya da vektördeki) bileşen sayısı.
	constexpr uint32_t ShaderDataTypeComponentCount(ShaderDataType type) {
		switch (type) {
		case ShaderDataType::Float: case ShaderDataType::Int: case ShaderDataType::UInt:    return 1;
		case ShaderDataType::Float2: case ShaderDataType::Int2: case ShaderDataType::UInt2: return 2;
		case ShaderDataType::Float3: case ShaderDataType::Int3: case ShaderDataType::UInt3: return 3;
		case ShaderDataType::Float4: case ShaderDataType::Int4: case ShaderDataType::UInt4: case ShaderDataType::UByte4Norm: return 4;
		case ShaderDataType::Mat3: return 3;
		case ShaderDataType::Mat4: return 4;
		case ShaderDataType::None: break;
		}
		return 0;
	}

	// Kaç vertex girdisi konumu (location) kaplar? Matrisler sütun başına bir konum kullanır.
	constexpr uint32_t ShaderDataTypeLocationCount(ShaderDataType type) {
		switch (type) {
		case ShaderDataType::Mat3: return 3;
		case ShaderDataType::Mat4: return 4;
		case ShaderDataType::None: return 0;
		default: return 1;
		}
	}

	constexpr bool ShaderDataTypeIsInteger(ShaderDataType type) {
		switch (type) {
		case ShaderDataType::Int: case ShaderDataType::Int2: case ShaderDataType::Int3: case ShaderDataType::Int4:
		case ShaderDataType::UInt: case ShaderDataType::UInt2: case ShaderDataType::UInt3: case ShaderDataType::UInt4:
			return true;
		default:
			return false;
		}
	}

	struct VertexElement {
		std::string name;	// shader'daki girdinin adı (hata mesajları ve reflection karşılaştırması için)
		ShaderDataType type = ShaderDataType::None;
		uint32_t size = 0;
		uint32_t offset = 0;
		bool normalized = false;

		VertexElement() = default;
		VertexElement(ShaderDataType type, std::string name, bool normalized = false)
			: name(std::move(name)), type(type), size(ShaderDataTypeSize(type)), offset(0), normalized(normalized) {}

		uint32_t getComponentCount() const { return ShaderDataTypeComponentCount(type); }
		uint32_t getLocationCount() const { return ShaderDataTypeLocationCount(type); }
	};

	enum class VertexInputRate : uint8_t { PerVertex, PerInstance };

	// Bir vertex buffer slot'undaki verinin düzeni. Elemanlar sırayla shader girdilerine (location 0, 1, ...) eşlenir.
	class VertexLayout {
	public:
		VertexLayout() = default;
		VertexLayout(std::initializer_list<VertexElement> elements, VertexInputRate inputRate = VertexInputRate::PerVertex)
			: m_elements(elements), m_inputRate(inputRate) { calculateOffsetsAndStride(); }

		uint32_t getStride() const { return m_stride; }
		VertexInputRate getInputRate() const { return m_inputRate; }
		const std::vector<VertexElement>& getElements() const { return m_elements; }

		auto begin() const { return m_elements.begin(); }
		auto end() const { return m_elements.end(); }
	private:
		void calculateOffsetsAndStride() {
			m_stride = 0;
			for (auto& element : m_elements) {
				element.offset = m_stride;
				m_stride += element.size;
			}
		}

		std::vector<VertexElement> m_elements;
		VertexInputRate m_inputRate = VertexInputRate::PerVertex;
		uint32_t m_stride = 0;
	};
}
