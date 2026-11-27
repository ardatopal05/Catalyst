#include "Renderer/Mesh/Mesh.h"

using namespace Catalyst;

std::unique_ptr<Mesh> Mesh::createTriangle() {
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
	va->addVertexBuffer(vb);
	va->setIndexBuffer(ib);
	return std::make_unique<Mesh>(std::move(va));
}

std::unique_ptr<Mesh> Mesh::createQuad() {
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
	va->addVertexBuffer(vb);
	va->setIndexBuffer(ib);
	return std::make_unique<Mesh>(std::move(va));
}