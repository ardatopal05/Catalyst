#include "Renderer.h"
#include "RendererAPI.h"
#include "VertexArray.h"
#include "Mesh.h"
#include "Shader.h"
#include <thread>
#include <chrono>

using namespace Catalyst;

Renderer::API Renderer::s_api = Renderer::API::None;

Renderer::Renderer(API api) {
	s_api = api;
	switch (api) {
	case API::OpenGL: m_api = std::make_unique<OpenGL_RendererAPI>(); break;
	case API::Direct3D: m_api = std::make_unique<DirectX_RendererAPI>(); break;
	case API::Vulkan: /*m_api = std::make_unique<Vulkan_RendererAPI>();*/ break;
	}
}

Renderer::~Renderer() = default;

void Renderer::switchAPI(std::unique_ptr<RendererAPI> newAPI) {
	m_api = std::move(newAPI);
	m_api->api_init();
}

void Renderer::onWindowResize(int width, int height) {
	m_api->api_setViewport(0, 0, width, height);
}

void Renderer::clear() {
	m_api->api_clear();
}

void Renderer::init() {
	if(s_api == API::OpenGL)
		static_cast<OpenGL_RendererAPI*>(m_api.get())->GLADLoader();

	m_api->api_init();
	m_defaultShader = Shader::createDefault();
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

void Renderer::drawIndexed(const std::shared_ptr<Mesh>& mesh) {
	drawIndexed(mesh->getVertexArray());
}

void Renderer::drawTriangle(const glm::vec4& color) {
	m_defaultShader->bind();
	m_defaultShader->setFloat4("u_Color", color);
	drawIndexed(Mesh::getTriangle());
}

void Renderer::drawQuad(const glm::vec4& color) {
	m_defaultShader->bind();
	m_defaultShader->setFloat4("u_Color", color);
	drawIndexed(Mesh::getQuad());
}