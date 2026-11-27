#pragma once
#include <cstdint>

namespace Catalyst {
	class RendererAPI {
	public:
		RendererAPI() = default;
		virtual void api_init() = 0;
		virtual void api_setViewport(int x, int y, int width, int height) = 0;
		virtual void api_setClearColor(float r, float g, float b, float a) = 0;
		virtual void api_clear() = 0;
		virtual void api_swapBuffers(void* nativeWindowHandle) = 0;
		virtual void api_drawIndexed(uint32_t indexCount) = 0;

		virtual ~RendererAPI() = default;
	};
}
