#include "Platform/OpenGL/OpenGL_VertexArray.h"
#include "Core/Log/EngineLog.h"
#include <glad/glad.h>

using namespace Catalyst;

static GLenum ShaderDataTypeToOpenGLBaseType(ShaderDataType type) {
	switch (type) {
	case ShaderDataType::Float:    return GL_FLOAT;
	case ShaderDataType::Float2:   return GL_FLOAT;
	case ShaderDataType::Float3:   return GL_FLOAT;
	case ShaderDataType::Float4:   return GL_FLOAT;
	case ShaderDataType::Mat3:     return GL_FLOAT;
	case ShaderDataType::Mat4:     return GL_FLOAT;
	case ShaderDataType::Int:      return GL_INT;
	case ShaderDataType::Int2:     return GL_INT;
	case ShaderDataType::Int3:     return GL_INT;
	case ShaderDataType::Int4:     return GL_INT;
	// GL_BOOL vertex attribute tipi olarak geçersiz (GL_INVALID_ENUM); 1 baytlık tamsayı olarak gönderilir.
	case ShaderDataType::Bool:     return GL_UNSIGNED_BYTE;
	case ShaderDataType::None:     break;
	}
	return 0;
}

OpenGL_VertexArray::OpenGL_VertexArray() {
	glCreateVertexArrays(1, &m_rendererID);
}

OpenGL_VertexArray::~OpenGL_VertexArray() {
	glDeleteVertexArrays(1, &m_rendererID);
}

void OpenGL_VertexArray::bind() const {
	glBindVertexArray(m_rendererID);
}

void OpenGL_VertexArray::unbind() const {
	glBindVertexArray(0);
}

void OpenGL_VertexArray::addVertexBuffer(std::unique_ptr<VertexBuffer> vertexBuffer) {
	const auto& layout = vertexBuffer->getLayout();
	if (layout.getElements().empty()) {
		CATALYST_CORE_ERROR("addVertexBuffer: vertex buffer layout'u boş, buffer eklenmedi.");
		return;
	}
	glBindVertexArray(m_rendererID);
	vertexBuffer->bind();

	const GLsizei stride = static_cast<GLsizei>(layout.getStride());
	for (const auto& element : layout) {
		const GLenum baseType = ShaderDataTypeToOpenGLBaseType(element.type);
		switch (element.type) {
		case ShaderDataType::Float:
		case ShaderDataType::Float2:
		case ShaderDataType::Float3:
		case ShaderDataType::Float4: {
			glEnableVertexAttribArray(m_vertexBufferIndex);
			glVertexAttribPointer(m_vertexBufferIndex, static_cast<GLint>(element.getComponentCount()), baseType,
				element.normalized ? GL_TRUE : GL_FALSE, stride, reinterpret_cast<const void*>(element.offset));
			m_vertexBufferIndex++;
			break;
		}
		// Tamsayı attribute'lar glVertexAttribIPointer ister; aksi halde float'a çevrilip shader'a bozuk ulaşır
		// (ileride entity ID / bone index gibi veriler için kritik).
		case ShaderDataType::Int:
		case ShaderDataType::Int2:
		case ShaderDataType::Int3:
		case ShaderDataType::Int4:
		case ShaderDataType::Bool: {
			glEnableVertexAttribArray(m_vertexBufferIndex);
			glVertexAttribIPointer(m_vertexBufferIndex, static_cast<GLint>(element.getComponentCount()), baseType,
				stride, reinterpret_cast<const void*>(element.offset));
			m_vertexBufferIndex++;
			break;
		}
		// Matrisler tek attribute'a sığmaz (boyut en fazla 4): her sütun ayrı bir attribute location kullanır.
		case ShaderDataType::Mat3:
		case ShaderDataType::Mat4: {
			const uint32_t columns = (element.type == ShaderDataType::Mat3) ? 3 : 4;
			for (uint32_t column = 0; column < columns; ++column) {
				glEnableVertexAttribArray(m_vertexBufferIndex);
				glVertexAttribPointer(m_vertexBufferIndex, static_cast<GLint>(columns), baseType,
					element.normalized ? GL_TRUE : GL_FALSE, stride,
					reinterpret_cast<const void*>(element.offset + sizeof(float) * columns * column));
				m_vertexBufferIndex++;
			}
			break;
		}
		case ShaderDataType::None:
			CATALYST_CORE_ERROR("addVertexBuffer: '{0}' elemanının tipi None.", element.name);
			break;
		}
	}
	m_vertexBuffers.push_back(std::move(vertexBuffer));
}

void OpenGL_VertexArray::setIndexBuffer(std::unique_ptr<IndexBuffer> indexBuffer) {
	glBindVertexArray(m_rendererID);
	indexBuffer->bind();
	m_indexBuffer = std::move(indexBuffer);
}
