#include "Platform/OpenGL/OpenGL_Buffer.h"
#include <glad/glad.h>

using namespace Catalyst;

// Buffer'lar DSA (glCreateBuffers + glNamedBufferData) ile oluşturulur: oluşturma sırasında hiçbir
// binding noktasına dokunulmaz. Eskiden GL_ELEMENT_ARRAY_BUFFER'a bind etmek, o an bağlı olan (başka bir
// mesh'e ait) VAO'nun index buffer'ını sessizce değiştiriyordu.

// Vertex Buffer
OpenGL_VertexBuffer::OpenGL_VertexBuffer(const float* vertices, uint32_t size) {
	glCreateBuffers(1, &m_rendererID);
	glNamedBufferData(m_rendererID, size, vertices, GL_STATIC_DRAW);
}
OpenGL_VertexBuffer::~OpenGL_VertexBuffer() {
	glDeleteBuffers(1, &m_rendererID);
}
void OpenGL_VertexBuffer::bind() const {
	glBindBuffer(GL_ARRAY_BUFFER, m_rendererID);
}
void OpenGL_VertexBuffer::unbind() const {
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// Index Buffer
OpenGL_IndexBuffer::OpenGL_IndexBuffer(const uint32_t* indices, uint32_t count) :m_count(count) {
	glCreateBuffers(1, &m_rendererID);
	glNamedBufferData(m_rendererID, count * sizeof(uint32_t), indices, GL_STATIC_DRAW);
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
