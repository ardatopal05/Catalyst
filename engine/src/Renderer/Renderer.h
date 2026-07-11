#pragma once
#include "../Core/Window.h"
#include "glm/glm.hpp"
#include <memory>

namespace Catalyst {
	class RendererAPI;
	class VertexArray;
	class Mesh;
	class Shader;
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
		void drawTriangle(const glm::vec4& color = {1.0f, 1.0f, 1.0f, 1.0f});
		void drawQuad(const glm::vec4& clolor = { 1.0f, 1.0f, 1.0f, 1.0f });
	private:
		~Renderer();
		std::unique_ptr<RendererAPI> m_api;
		std::unique_ptr<Shader> m_defaultShader;
		static API s_api;
	};
}