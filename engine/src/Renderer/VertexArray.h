#pragma once
#include "Renderer/Buffer.h"

#include <memory>
#include <vector>

namespace Catalyst {
	// Vertex/index buffer'ların sahibi (Faz 2'de GL backend'inin iç detayı olacak; public arayüzden çıkacak).
	class VertexArray {
	public:
		virtual ~VertexArray() = default;

		virtual void bind() const = 0;
		virtual void unbind() const = 0;

		// Sahiplik VertexArray'e geçer.
		virtual void addVertexBuffer(std::unique_ptr<VertexBuffer> vertexBuffer) = 0;
		virtual void setIndexBuffer(std::unique_ptr<IndexBuffer> indexBuffer) = 0;

		virtual const std::vector<std::unique_ptr<VertexBuffer>>& getVertexBuffers() const = 0;
		virtual const IndexBuffer& getIndexBuffer() const = 0;

		static std::unique_ptr<VertexArray> create();
	};
}
