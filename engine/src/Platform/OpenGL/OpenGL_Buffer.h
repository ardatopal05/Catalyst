#pragma once
#include "Renderer/Buffer.h"

namespace Catalyst {
	class OpenGL_VertexBuffer : public VertexBuffer {
	public:
		OpenGL_VertexBuffer(const float* vertices, uint32_t size);
		virtual ~OpenGL_VertexBuffer();

		virtual void bind() const override;
		virtual void unbind() const override;

		virtual const BufferLayout& getLayout() const override { return m_layout; }
		virtual void setLayout(const BufferLayout& layout) override { m_layout = layout; }
	private:
		uint32_t m_rendererID = 0;
		BufferLayout m_layout;
	};

	class OpenGL_IndexBuffer : public IndexBuffer {
	public:
		OpenGL_IndexBuffer(const uint32_t* indices, uint32_t count);
		virtual ~OpenGL_IndexBuffer();
		virtual void bind() const override;
		virtual void unbind() const override;
		virtual uint32_t getCount() const override { return m_count; }
	private:
		uint32_t m_rendererID = 0;
		uint32_t m_count = 0;
	};
}