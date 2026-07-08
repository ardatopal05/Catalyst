#include "OpenGL_VertexArray.h"
#include <glad/glad.h>
#include <iostream>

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
	case ShaderDataType::Bool:     return GL_BOOL;
	}
	return 0;
}

OpenGL_VertexArray::OpenGL_VertexArray() {
	glGenVertexArrays(1, &m_rendererID);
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

void OpenGL_VertexArray::addVertexBuffer(const std::shared_ptr<VertexBuffer>& vertexBuffer) {
	if (vertexBuffer->getLayout().getElements().empty()) {
		std::cout << "Vertex Buffer Layout is Empty!"; return;
	}
	glBindVertexArray(m_rendererID);
	vertexBuffer->bind();

	const auto& layout = vertexBuffer->getLayout();
	for (const auto& element : layout) {
		glEnableVertexAttribArray(m_vertexBufferIndex);
		glVertexAttribPointer(
			m_vertexBufferIndex,
			element.getComponentCount(),
			ShaderDataTypeToOpenGLBaseType(element.type),
			element.normalized ? GL_TRUE : GL_FALSE,
			layout.getStride(),
			(const void*)element.offset
		);
		m_vertexBufferIndex++;
	}
	m_vertexBuffers.push_back(vertexBuffer);
}

void OpenGL_VertexArray::setIndexBuffer(const std::shared_ptr<IndexBuffer>& indexBuffer) {
	glBindVertexArray(m_rendererID);
	indexBuffer->bind();
	m_indexBuffer = indexBuffer;
}
