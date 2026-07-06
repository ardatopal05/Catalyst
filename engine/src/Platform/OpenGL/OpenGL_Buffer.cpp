#include "OpenGL_Buffer.h"
#include <glad/glad.h>

using namespace Catalyst;

// Vertex Buffer
OpenGL_VertexBuffer::OpenGL_VertexBuffer(float* vertices, uint32_t size) {
	glGenBuffers(1, &m_rendererID);
	glBindBuffer(GL_ARRAY_BUFFER, m_rendererID);
	glBufferData(GL_ARRAY_BUFFER, size, vertices, GL_STATIC_DRAW);
}
OpenGL_VertexBuffer::~OpenGL_VertexBuffer() {
	glDeleteBuffers(1, &m_rendererID);
}
void OpenGL_VertexBuffer::bind() const {
	glBindBuffer(GL_ARRAY_BUFFER, m_rendererID);
}
void OpenGL_VertexBuffer::unbind() const {
	glBindBuffer(GL_ARRAY_BUFFER, NULL);
}

// Index Buffer
OpenGL_IndexBuffer::OpenGL_IndexBuffer(uint32_t* indices, uint32_t count) :m_count(count) {
	glGenBuffers(1, &m_rendererID);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_rendererID);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, count * sizeof(uint32_t), indices, GL_STATIC_DRAW);
}
OpenGL_IndexBuffer::~OpenGL_IndexBuffer() {
	glDeleteBuffers(1, &m_rendererID);
}
void OpenGL_IndexBuffer::bind() const {
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_rendererID);
}
void OpenGL_IndexBuffer::unbind() const {
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}
