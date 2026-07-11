#include "Mesh.h"

using namespace Catalyst;

static std::shared_ptr<Mesh> buildTriangle() {
	float vertices[9] = {
		-0.5f,-0.5f,0.0f,
		 0.5f,-0.5f,0.0f,
		 0.0f,0.5f,0.0f 
	};
	uint32_t indices[3] = { 0, 1, 2 };
	auto vb = VertexBuffer::create(vertices, sizeof(vertices));
	vb->setLayout({ { ShaderDataType::Float3, "a_Position" } });
	auto ib = IndexBuffer::create(indices, 3);
	auto va = VertexArray::create();
	va->addVertexBuffer(std::move(vb));
	va->setIndexBuffer(std::move(ib));
	return std::make_shared<Mesh>(std::move(va));
}

static std::shared_ptr<Mesh> buildQuad() {
	float vertices[12] = { 
		-0.5f,-0.5f,0.0f,
		 0.5f,-0.5f,0.0f,
		 0.5f,0.5f,0.0f,
		-0.5f,0.5f,0.0f 
	};
	uint32_t indices[6] = { 0,1,2,	2,3,0 };
	auto vb = VertexBuffer::create(vertices, sizeof(vertices));
	vb->setLayout({ { ShaderDataType::Float3, "a_Position" } });
	auto ib = IndexBuffer::create(indices, 6);
	auto va = VertexArray::create();
	va->addVertexBuffer(std::move(vb));
	va->setIndexBuffer(std::move(ib));
	return std::make_shared<Mesh>(std::move(va));
}

const std::shared_ptr<Mesh>& Mesh::getTriangle() {
	static std::shared_ptr<Mesh> s_triangle = buildTriangle();
	return s_triangle;
}

const std::shared_ptr<Mesh>& Mesh::getQuad() {
	static std::shared_ptr<Mesh> s_quad = buildQuad();
	return s_quad;
}