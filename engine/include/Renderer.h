#pragma once
#include "RendererAPI.h"
#include "Window.h"
#include <memory>

namespace Catalyst {
	class Renderer {
	public:
		enum class API{None=0, OpenGL, Direct3D, Vulkan};
		API getAPI() { return s_api; };
		Renderer(API api);
		void init();
		void onWindowResize(int width, int height);
		void clear();
		void setClearColor(float r, float g, float b, float a);
		void swapBuffers(Window& window);
		void switchAPI(std::unique_ptr<RendererAPI> newAPI);
	private:
		std::unique_ptr<RendererAPI> m_api = std::make_unique<OpenGL_RendererAPI>();
		API s_api;
	};
}