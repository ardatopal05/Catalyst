#include "Renderer/Renderer.h"
#include "Renderer/RendererAPI.h"
#include "Renderer/VertexArray.h"
#include "Renderer/Mesh/Mesh.h"
#include "Renderer/Shader.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Platform/OpenGL/OpenGL_RendererAPI.h"

using namespace Catalyst;

GraphicsAPI Renderer::s_api = GraphicsAPI::None;

Renderer::Renderer(GraphicsAPI api) {
	s_api = api;
	switch (api) {
	case GraphicsAPI::OpenGL: m_api = std::make_unique<OpenGL_RendererAPI>(); break;
	case GraphicsAPI::Vulkan:
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		break;
	}
	if (!m_api)
		CATALYST_CORE_CRITICAL("Renderer: {0} henüz desteklenmiyor.", toString(api));
}

Renderer::~Renderer() {
	shutdown();
}

bool Renderer::init() {
	CATALYST_PROFILE_FUNCTION();
	if (!m_api)
		return false;

	m_api->api_init();
	m_defaultShader = Shader::create("engine://shaders/Default.vert", "engine://shaders/Default.frag");

	m_trianglePrimitive = m_meshPool.add(Mesh::createTriangle());
	m_quadPrimitive = m_meshPool.add(Mesh::createQuad());
	return true;
}

void Renderer::shutdown() {
	m_meshPool.clear();
	m_trianglePrimitive = {};
	m_quadPrimitive = {};
	m_defaultShader.reset();
	m_api.reset();
}

void Renderer::onFramebufferResize(uint32_t width, uint32_t height) {
	m_api->api_setViewport(0, 0, static_cast<int>(width), static_cast<int>(height));
}

void Renderer::clear() {
	m_api->api_clear();
}

void Renderer::setClearColor(float r, float g, float b, float a) {
	m_api->api_setClearColor(r, g, b, a);
}

void Renderer::drawIndexed(const VertexArray& vertexArray) {
	vertexArray.bind();
	m_api->api_drawIndexed(vertexArray.getIndexBuffer().getCount());
}

void Renderer::drawIndexed(MeshHandle mesh) {
	Mesh* resolved = m_meshPool.resolve(mesh);
	if (!resolved) {
		CATALYST_CORE_WARN("drawIndexed: geçersiz ya da artık yaşamayan bir MeshHandle kullanıldı.");
		return;
	}
	drawIndexed(resolved->getVertexArray());
}

void Renderer::drawIndexed(Primitive shape, const glm::vec4& color) {
	CATALYST_PROFILE_FUNCTION();
	MeshHandle target;
	switch (shape) {
	case Primitive::Triangle: target = m_trianglePrimitive; break;
	case Primitive::Quad:     target = m_quadPrimitive; break;
	}
	m_defaultShader->bind();
	m_defaultShader->setFloat4("u_Color", color);
	drawIndexed(target);
}
