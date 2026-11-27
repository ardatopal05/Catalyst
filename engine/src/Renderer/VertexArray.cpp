#include "Renderer/VertexArray.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_VertexArray.h"
#include "Core/Log/EngineLog.h"

namespace Catalyst {
	std::unique_ptr<VertexArray> VertexArray::create() {
		switch (Renderer::getAPI()) {
		case GraphicsAPI::OpenGL: return std::make_unique<OpenGL_VertexArray>();
		case GraphicsAPI::Vulkan:
		case GraphicsAPI::Direct3D12:
		case GraphicsAPI::None:
			break;
		}
		CATALYST_CORE_ERROR("VertexArray::create: {0} için desteklenmiyor.", toString(Renderer::getAPI()));
		return nullptr;
	}
}
