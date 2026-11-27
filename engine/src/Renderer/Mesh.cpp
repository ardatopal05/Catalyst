#include "Renderer/Mesh.h"
#include "RHI/RHIDevice.h"

#include <array>
#include <string>

using namespace Catalyst;

namespace {
	template<size_t VertexFloats, size_t IndexCount>
	Mesh createMesh(RHI::Device& device, const std::array<float, VertexFloats>& vertices, const std::array<uint32_t, IndexCount>& indices, const std::string& name) {
		Mesh mesh;
		mesh.vertexBuffer = device.createBuffer(
			{ .size = sizeof(vertices), .usage = RHI::BufferUsage::Vertex, .debugName = name + ".Vertices" },
			std::span<const float>(vertices));
		mesh.indexBuffer = device.createBuffer(
			{ .size = sizeof(indices), .usage = RHI::BufferUsage::Index, .debugName = name + ".Indices" },
			std::span<const uint32_t>(indices));
		mesh.indexCount = static_cast<uint32_t>(IndexCount);
		mesh.indexType = RHI::IndexType::U32;
		return mesh;
	}
}

const RHI::VertexLayout& Mesh::getPositionLayout() {
	static const RHI::VertexLayout layout = { { RHI::ShaderDataType::Float3, "POSITION" } };
	return layout;
}

Mesh Mesh::createTriangle(RHI::Device& device) {
	constexpr std::array<float, 9> vertices = {
		-0.5f, -0.5f, 0.0f,
		 0.5f, -0.5f, 0.0f,
		 0.0f,  0.5f, 0.0f,
	};
	constexpr std::array<uint32_t, 3> indices = { 0, 1, 2 };
	return createMesh(device, vertices, indices, "Triangle");
}

Mesh Mesh::createQuad(RHI::Device& device) {
	constexpr std::array<float, 12> vertices = {
		-0.5f, -0.5f, 0.0f,
		 0.5f, -0.5f, 0.0f,
		 0.5f,  0.5f, 0.0f,
		-0.5f,  0.5f, 0.0f,
	};
	constexpr std::array<uint32_t, 6> indices = { 0, 1, 2, 2, 3, 0 };
	return createMesh(device, vertices, indices, "Quad");
}

void Mesh::destroy(RHI::Device& device) {
	device.destroyBuffer(vertexBuffer);
	device.destroyBuffer(indexBuffer);
	vertexBuffer = {};
	indexBuffer = {};
	indexCount = 0;
}
