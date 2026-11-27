#include "Renderer/Buffer.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_Buffer.h"

using namespace Catalyst;

std::unique_ptr<VertexBuffer> VertexBuffer::create(const float* vertices, uint32_t size) {
	switch (Renderer::getAPI()) {
	case GraphicsAPI::OpenGL: return std::make_unique<OpenGL_VertexBuffer>(vertices, size);
	default: return nullptr;
	}
}

std::unique_ptr<IndexBuffer> IndexBuffer::create(const uint32_t* indices, uint32_t count) {
	switch (Renderer::getAPI()) {
	case GraphicsAPI::OpenGL: return std::make_unique<OpenGL_IndexBuffer>(indices, count);
	default: return nullptr;
	}
}
