#pragma once
#include "Core/Window.h"
#include "Core/ResourcePool.h"
#include "Renderer/Mesh/Mesh.h"
#include <glm/glm.hpp>
#include <memory>

namespace Catalyst {
	class RendererAPI;
	class VertexArray;
	class Shader;

	class Renderer {
		friend class CatalystApplication;
	public:
		enum class API{None=0, OpenGL, Direct3D, Vulkan};
		static API getAPI() { return s_api; };

		// Grafik API'si başlangıçta seçilir ve çalışırken değişmez (roadmap 2.7).
		Renderer(API api);
		void onWindowResize(int width, int height);
		void clear();
		void setClearColor(float r, float g, float b, float a);
		void swapBuffers(Window& window);

		void drawIndexed(const std::shared_ptr<VertexArray>& vertexArray);
		void drawIndexed(MeshHandle mesh);
		void drawIndexed(Primitive shape, const glm::vec4& color = glm::vec4(1.0f));
	private:
		~Renderer();
		// Motor tarafından (CatalystApplication) pencere/context oluşturulduktan sonra çağrılır.
		void init();

		std::unique_ptr<RendererAPI> m_api;
		std::unique_ptr<Shader> m_defaultShader;
		ResourcePool<Mesh> m_meshPool;
		MeshHandle m_trianglePrimitive;
		MeshHandle m_quadPrimitive;
		static API s_api;
	};
}
