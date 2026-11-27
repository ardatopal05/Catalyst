#include "Renderer/GraphicsContext.h"
#include "Core/Log/EngineLog.h"
#include "Platform/OpenGL/OpenGL_Context.h"

using namespace Catalyst;

std::unique_ptr<GraphicsContext> GraphicsContext::create(GraphicsAPI api) {
	switch (api) {
	case GraphicsAPI::OpenGL:
		return std::make_unique<OpenGL_Context>();
	case GraphicsAPI::Vulkan:
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		break;
	}
	CATALYST_CORE_CRITICAL("GraphicsContext: {0} henüz desteklenmiyor.", toString(api));
	return nullptr;
}
