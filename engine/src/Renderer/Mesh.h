#pragma once
#include "VertexArray.h"
#include <memory>

namespace Catalyst {
	class Mesh {
	public:
		Mesh(const std::shared_ptr<VertexArray>& vertexArray) : m_vertexArray(vertexArray) {}
		const std::shared_ptr<VertexArray>& getVertexArray() const { return m_vertexArray; }

		static const std::shared_ptr<Mesh>& getTriangle();
		static const std::shared_ptr<Mesh>& getQuad();
	private:
		std::shared_ptr<VertexArray> m_vertexArray;
	};
}