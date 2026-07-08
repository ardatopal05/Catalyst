#include "VertexArray.h"
#include "Renderer.h"
#include "../engine/src/Platform/OpenGL/OpenGL_VertexArray.h"
#include <iostream>

namespace Catalyst {
	std::unique_ptr<VertexArray> VertexArray::create() {
		switch (Renderer::getAPI()) {
		case Renderer::API::None: std::cout << "RendererAPI cannot be None!"; return nullptr;
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_VertexArray>();
		}
		std::cout << "Unknown API";
		return nullptr;
	}
}