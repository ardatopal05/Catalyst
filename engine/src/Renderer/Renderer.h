#pragma once
#include "../Core/Window.h"
#include <memory>


namespace Catalyst {
	class RendererAPI;
	class VertexArray;
	class Mesh;
	class Renderer {
		friend class CatalystApplication;
	public:
		enum class API{None=0, OpenGL, Direct3D, Vulkan};
		static API getAPI() { return s_api; };
		Renderer(API api);
		void init();
		void onWindowResize(int width, int height);
		void clear();
		void setClearColor(float r, float g, float b, float a);
		void swapBuffers(Window& window);
		void switchAPI(std::unique_ptr<RendererAPI> newAPI);

		void drawIndexed(const std::shared_ptr<VertexArray>& vertexArray);
		void drawIndexed(const std::shared_ptr<Mesh>& mesh);
		void drawTriangle(); //debug triangle
	private:
		~Renderer();
		std::unique_ptr<RendererAPI> m_api;
		static API s_api;
	};
}