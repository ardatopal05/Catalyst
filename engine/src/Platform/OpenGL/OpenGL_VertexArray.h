#pragma once
#include "Renderer/VertexArray.h"

namespace Catalyst {
	class OpenGL_VertexArray : public VertexArray {
	public:
		OpenGL_VertexArray();
		~OpenGL_VertexArray() override;

		void bind() const override;
		void unbind() const override;

		void addVertexBuffer(std::unique_ptr<VertexBuffer> vertexBuffer) override;
		void setIndexBuffer(std::unique_ptr<IndexBuffer> indexBuffer) override;

		const std::vector<std::unique_ptr<VertexBuffer>>& getVertexBuffers() const override { return m_vertexBuffers; }
		const IndexBuffer& getIndexBuffer() const override { return *m_indexBuffer; }
	private:
		uint32_t m_rendererID = 0;
		uint32_t m_vertexBufferIndex = 0;
		std::vector<std::unique_ptr<VertexBuffer>> m_vertexBuffers;
		std::unique_ptr<IndexBuffer> m_indexBuffer;
	};
}
