#include "Renderer/Renderer.h"
#include "Renderer/RendererAPI.h"
#include "Renderer/VertexArray.h"
#include "Renderer/Mesh/Mesh.h"
#include "Renderer/Shader.h"
#include "Core/ResourcePool.h"
#include "Core/Log/EngineLog.h"
#include "Platform/OpenGL/OpenGL_RendererAPI.h"

using namespace Catalyst;

Renderer::API Renderer::s_api = Renderer::API::None;

Renderer::Renderer(API api) {
	s_api = api;
	switch (api) {
	case API::OpenGL: m_api = std::make_unique<OpenGL_RendererAPI>(); break;
	case API::Direct3D: /*m_api = std::make_unique<DirectX_RendererAPI>();*/ break;
	case API::Vulkan: /*m_api = std::make_unique<Vulkan_RendererAPI>();*/ break;
	case API::None: break;
	}
	if (!m_api)
		CATALYST_CORE_CRITICAL("Renderer: seçilen grafik API'si desteklenmiyor (API={0}).", static_cast<int>(api));
}

Renderer::~Renderer() = default;

void Renderer::onWindowResize(int width, int height) {
	m_api->api_setViewport(0, 0, width, height);
}

void Renderer::clear() {
	m_api->api_clear();
}

void Renderer::init() {
	// API'ye özel başlatma (ör. OpenGL fonksiyon yükleyicisi) backend'in kendi api_init()'inde yapılır.
	m_api->api_init();
	m_defaultShader = Shader::createDefault();

	m_trianglePrimitive = m_meshPool.add(Mesh::createTriangle());
	m_quadPrimitive = m_meshPool.add(Mesh::createQuad());
}

void Renderer::setClearColor(float r, float g, float b, float a) {
	m_api->api_setClearColor(r, g, b, a);
}

void Renderer::swapBuffers(Window& window) {
	m_api->api_swapBuffers(window.getWindowPointer());
}

void Renderer::drawIndexed(const std::shared_ptr<VertexArray>& vertexArray) {
	vertexArray->bind();
	m_api->api_drawIndexed(vertexArray->getIndexBuffer()->getCount());
}

void Renderer::drawIndexed(MeshHandle mesh) {
	Mesh* resolved = m_meshPool.resolve(mesh);
	if (!resolved) {
		CATALYST_CORE_WARN("drawIndexed: geçersiz ya da artık yaşamayan bir MeshHandle kullanıldı.");
		return;
	}
	VertexArray& va = resolved->getVertexArray();
	va.bind();
	m_api->api_drawIndexed(va.getIndexBuffer()->getCount());
}

void Renderer::drawIndexed(Primitive shape, const glm::vec4& color) {
	MeshHandle target;
	switch (shape) {
	case Primitive::Triangle: target = m_trianglePrimitive; break;
	case Primitive::Quad:     target = m_quadPrimitive; break;
	}
	m_defaultShader->bind();
	m_defaultShader->setFloat4("u_Color", color);
	drawIndexed(target);
}
