#pragma once
#include "Renderer/RendererAPI.h"

namespace Catalyst {
	class OpenGL_RendererAPI : public RendererAPI {
	public:
		// GL fonksiyonlarını (GLAD) yükler ve varsayılan durumu kurar. Context bu noktada current olmalı.
		void api_init() override;
		void api_setViewport(int x, int y, int width, int height) override;
		void api_setClearColor(float r, float g, float b, float a) override;
		void api_clear() override;
		void api_swapBuffers(void* nativeWindowHandle) override;
		void api_drawIndexed(uint32_t indexCount) override;
	};
}
