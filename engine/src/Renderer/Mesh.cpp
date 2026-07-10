#include "Mesh.h"

using namespace Catalyst;

std::shared_ptr<Mesh> Mesh::createTriangle() {
	float vertices[9] = {
		-0.5f, -0.5f, 0.0f,
		 0.5f, -0.5f, 0.0f,
		 0.0f,  0.5f, 0.0f
	};
	uint32_t indices[3] = { 0, 1, 2 };

	auto vertexBuffer = VertexBuffer::create(vertices, sizeof(vertices));
	vertexBuffer->setLayout({ { ShaderDataType::Float3, "a_Position" } });
	auto indexBuffer = IndexBuffer::create(indices, 3);

	auto vertexArray = VertexArray::create();
	vertexArray->addVertexBuffer(std::move(vertexBuffer));
	vertexArray->setIndexBuffer(std::move(indexBuffer));

	return std::make_shared<Mesh>(std::move(vertexArray));
}

std::shared_ptr<Mesh> Mesh::createQuad() {
	float vertices[12] = {
		-0.5f, -0.5f, 0.0f,
		 0.5f, -0.5f, 0.0f,
		 0.5f,  0.5f, 0.0f,
		-0.5f,  0.5f, 0.0f
	};
	uint32_t indices[6] = { 0, 1, 2, 2, 3, 0 };

	auto vertexBuffer = VertexBuffer::create(vertices, sizeof(vertices));
	vertexBuffer->setLayout({ { ShaderDataType::Float3, "a_Position" } });
	auto indexBuffer = IndexBuffer::create(indices, 6);

	auto vertexArray = VertexArray::create();
	vertexArray->addVertexBuffer(std::move(vertexBuffer));
	vertexArray->setIndexBuffer(std::move(indexBuffer));

	return std::make_shared<Mesh>(std::move(vertexArray));
}