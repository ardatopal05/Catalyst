#include "Renderer/Buffer.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_Buffer.h"

using namespace Catalyst;

std::shared_ptr<VertexBuffer> VertexBuffer::create(float* vertices, uint32_t size) {
	switch (Renderer::getAPI()) {
	case Renderer::API::OpenGL: return std::make_unique<OpenGL_VertexBuffer>(vertices, size);
	default: return nullptr;
	}
}
std::shared_ptr<IndexBuffer> IndexBuffer::create(uint32_t* indices, uint32_t count) {
	switch (Renderer::getAPI()) {
	case Renderer::API::OpenGL: return std::make_unique<OpenGL_IndexBuffer>(indices, count);
	default: return nullptr;
	}
}