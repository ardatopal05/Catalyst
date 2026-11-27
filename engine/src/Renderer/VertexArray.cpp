#include "Renderer/VertexArray.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_VertexArray.h"
#include "Core/Log/EngineLog.h"

namespace Catalyst {
	std::unique_ptr<VertexArray> VertexArray::create() {
		switch (Renderer::getAPI()) {
		case Renderer::API::None: CATALYST_CORE_WARN("RendererAPI cannot be None!"); return nullptr;
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_VertexArray>();
		}
		CATALYST_CORE_WARN("Unknown API!");
		return nullptr;
	}
}