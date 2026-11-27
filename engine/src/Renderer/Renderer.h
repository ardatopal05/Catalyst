#pragma once
#include "Core/Base.h"
#include "Core/ResourcePool.h"
#include "Renderer/GraphicsAPI.h"
#include "Renderer/Mesh/Mesh.h"

#include <glm/glm.hpp>
#include <memory>

namespace Catalyst {
	class RendererAPI;
	class VertexArray;
	class Shader;

	// Geçici renderer: Faz 2'de RHI (alt) + Faz 5'te SceneRenderer (üst) olarak bölünecek.
	class CATALYST_API Renderer {
	public:
		static GraphicsAPI getAPI() { return s_api; };

		// Grafik API'si başlangıçta seçilir ve çalışırken değişmez (roadmap 2.7).
		explicit Renderer(GraphicsAPI api);
		~Renderer();
		Renderer(const Renderer&) = delete;
		Renderer& operator=(const Renderer&) = delete;

		void onFramebufferResize(uint32_t width, uint32_t height);
		void clear();
		void setClearColor(float r, float g, float b, float a);

		void drawIndexed(const VertexArray& vertexArray);
		void drawIndexed(MeshHandle mesh);
		void drawIndexed(Primitive shape, const glm::vec4& color = glm::vec4(1.0f));
	private:
		friend class Application;
		// Application tarafından, pencere/context oluşturulduktan sonra çağrılır.
		bool init();
		// GPU kaynaklarını context yok edilmeden önce serbest bırakır.
		void shutdown();

		std::unique_ptr<RendererAPI> m_api;
		std::unique_ptr<Shader> m_defaultShader;
		ResourcePool<Mesh> m_meshPool;
		MeshHandle m_trianglePrimitive;
		MeshHandle m_quadPrimitive;
		static GraphicsAPI s_api;
	};
}
