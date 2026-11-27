#pragma once
#include <cstdint>

namespace Catalyst {
	// Geçici çizim API'si; Faz 2'de RHI'nin CommandList'i ile değiştirilecek.
	// Context/pencere işleri (fonksiyon yükleme, vsync, present) burada değil, GraphicsContext'te.
	class RendererAPI {
	public:
		RendererAPI() = default;
		virtual ~RendererAPI() = default;

		virtual void api_init() = 0;
		virtual void api_setViewport(int x, int y, int width, int height) = 0;
		virtual void api_setClearColor(float r, float g, float b, float a) = 0;
		virtual void api_clear() = 0;
		virtual void api_drawIndexed(uint32_t indexCount) = 0;
	};
}
