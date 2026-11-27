#pragma once
#include "Renderer/RendererAPI.h"

namespace Catalyst {
	class OpenGL_RendererAPI : public RendererAPI {
	public:
		// Varsayılan GL durumunu kurar. GL fonksiyonları OpenGL_Context tarafından önceden yüklenmiş olmalı.
		void api_init() override;
		void api_setViewport(int x, int y, int width, int height) override;
		void api_setClearColor(float r, float g, float b, float a) override;
		void api_clear() override;
		void api_drawIndexed(uint32_t indexCount) override;
	};
}
