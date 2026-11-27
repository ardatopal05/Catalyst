#pragma once
#include "Renderer/VertexArray.h"
#include "Core/Handle.h"
#include <memory>

namespace Catalyst {
	class Mesh {
	public:
		explicit Mesh(std::unique_ptr<VertexArray> vertexArray) : m_vertexArray(std::move(vertexArray)) {}
		VertexArray& getVertexArray() const { return *m_vertexArray; }

		static std::unique_ptr<Mesh> createTriangle();
		static std::unique_ptr<Mesh> createQuad();
	private:
		std::unique_ptr<VertexArray> m_vertexArray;
	};
	using MeshHandle = Handle<Mesh>;

	enum class Primitive {
		Triangle, Quad
	};
}