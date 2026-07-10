#pragma once
#include "VertexArray.h"
#include <memory>

namespace Catalyst {
	class Mesh {
	public:
		Mesh(const std::shared_ptr<VertexArray>& vertexArray) : m_vertexArray(vertexArray) {}
		const std::shared_ptr<VertexArray>& getVertexArray() const { return m_vertexArray; }
		static std::shared_ptr<Mesh> createTriangle();
		static std::shared_ptr<Mesh> createQuad();
	private:
		std::shared_ptr<VertexArray> m_vertexArray;
	};
}