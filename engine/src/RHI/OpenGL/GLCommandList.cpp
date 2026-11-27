#include "RHI/OpenGL/GLCommandList.h"
#include "RHI/OpenGL/GLBackend.h"
#include "RHI/RHIDevice.h"
#include "RHI/ShaderCompiler.h"
#include "Core/Log/EngineLog.h"

#include <algorithm>
#include <cstring>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	GLenum toGL(CullMode mode) {
		switch (mode) {
		case CullMode::Front: return GL_FRONT;
		case CullMode::Back:  return GL_BACK;
		case CullMode::None:  break;
		}
		return GL_BACK;
	}

	GLenum toGL(CompareOp op) {
		switch (op) {
		case CompareOp::Never:          return GL_NEVER;
		case CompareOp::Less:           return GL_LESS;
		case CompareOp::Equal:          return GL_EQUAL;
		case CompareOp::LessOrEqual:    return GL_LEQUAL;
		case CompareOp::Greater:        return GL_GREATER;
		case CompareOp::NotEqual:       return GL_NOTEQUAL;
		case CompareOp::GreaterOrEqual: return GL_GEQUAL;
		case CompareOp::Always:         return GL_ALWAYS;
		}
		return GL_LESS;
	}

	GLenum toGL(BlendFactor factor) {
		switch (factor) {
		case BlendFactor::Zero:             return GL_ZERO;
		case BlendFactor::One:              return GL_ONE;
		case BlendFactor::SrcAlpha:         return GL_SRC_ALPHA;
		case BlendFactor::OneMinusSrcAlpha: return GL_ONE_MINUS_SRC_ALPHA;
		case BlendFactor::DstAlpha:         return GL_DST_ALPHA;
		case BlendFactor::OneMinusDstAlpha: return GL_ONE_MINUS_DST_ALPHA;
		case BlendFactor::SrcColor:         return GL_SRC_COLOR;
		case BlendFactor::OneMinusSrcColor: return GL_ONE_MINUS_SRC_COLOR;
		}
		return GL_ONE;
	}

	GLenum toGL(BlendOp op) {
		switch (op) {
		case BlendOp::Add:             return GL_FUNC_ADD;
		case BlendOp::Subtract:        return GL_FUNC_SUBTRACT;
		case BlendOp::ReverseSubtract: return GL_FUNC_REVERSE_SUBTRACT;
		case BlendOp::Min:             return GL_MIN;
		case BlendOp::Max:             return GL_MAX;
		}
		return GL_FUNC_ADD;
	}

	void setCapability(GLenum capability, bool enabled) {
		if (enabled) glEnable(capability);
		else glDisable(capability);
	}

	GLuint nativeBufferId(const Device& device, BufferHandle handle) {
		const Buffer* buffer = device.getBuffer(handle);
		return (buffer && buffer->native) ? static_cast<const GLBuffer&>(*buffer->native).id : 0;
	}
}

GLCommandList::GLCommandList(Device& device, GLBackend& backend) : m_device(device), m_backend(backend) {}

void GLCommandList::beginFrame() {
	// Push constant'ların bulunduğu ring bölgesi frame başında yeniden kullanılır: ilk çizimde yeniden gönderilsin.
	m_pushConstantsDirty = m_pushConstantExtent > 0;
}

void GLCommandList::beginRendering(const RenderingInfo& info) {
	for (const ColorAttachment& attachment : info.colorAttachments) {
		if (attachment.texture.isValid()) {
			CATALYST_CORE_ERROR("beginRendering: render target'lar Faz 3'te gelecek; şimdilik yalnızca swapchain'e çizilebilir.");
			return;
		}
	}

	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
	m_targetHeight = m_backend.getSwapchainHeight();
	const uint32_t width = m_backend.getSwapchainWidth();

	// Clear scissor'dan etkilenir: önce hedefin tamamına ayarla.
	setViewport({ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(m_targetHeight), 0.0f, 1.0f });
	setScissor({ 0, 0, width, m_targetHeight });

	if (!info.colorAttachments.empty() && info.colorAttachments[0].loadOp == LoadOp::Clear) {
		const ClearColor& c = info.colorAttachments[0].clearColor;
		const GLfloat color[4] = { c.r, c.g, c.b, c.a };
		glClearNamedFramebufferfv(0, GL_COLOR, 0, color);
	}
	m_depthAttachmentDiscard = false;
	if (info.hasDepth) {
		if (info.depthAttachment.loadOp == LoadOp::Clear) {
			setDepthWrite(true);	// GL'de clear, depth yazma maskesine uyar
			const GLfloat depth = info.depthAttachment.clearDepth;
			glClearNamedFramebufferfv(0, GL_DEPTH, 0, &depth);
		}
		m_depthAttachmentDiscard = info.depthAttachment.storeOp == StoreOp::DontCare;
	}
	m_inRendering = true;
}

void GLCommandList::endRendering() {
	// StoreOp::DontCare: sürücüye içeriğin artık gerekmediğini söyle (tile-based GPU'larda bant genişliği kazancı).
	if (m_depthAttachmentDiscard) {
		const GLenum attachment = GL_DEPTH;
		glInvalidateNamedFramebufferData(0, 1, &attachment);
	}
	m_inRendering = false;
}

void GLCommandList::setPipeline(PipelineHandle handle) {
	const GraphicsPipeline* pipeline = m_device.getPipeline(handle);
	const GLPipeline* native = (pipeline && pipeline->native) ? static_cast<const GLPipeline*>(pipeline->native.get()) : nullptr;
	if (native == m_pipeline)
		return;

	m_pipeline = native;
	if (!native)
		return;	// çizimler atlanacak (shader henüz derlenemedi)

	m_pipelinePushConstantSize = pipeline->pushConstantSize;
	++m_stats.pipelineChanges;

	if (native->program != m_boundProgram) {
		glUseProgram(native->program);
		m_boundProgram = native->program;
	}
	if (native->vao != m_boundVAO) {
		glBindVertexArray(native->vao);
		m_boundVAO = native->vao;
		// Vertex/index buffer bağlamaları VAO'nun durumudur: yeni VAO'ya hepsi yeniden uygulanmalı.
		m_dirtyVertexBuffers = (1u << MaxVertexBuffers) - 1;
		m_indexBufferDirty = true;
	}
	applyPipelineState(*native);
}

void GLCommandList::applyPipelineState(const GLPipeline& pipeline) {
	const bool force = !m_state.known;
	m_state.known = true;

	const bool cullEnabled = pipeline.rasterizer.cullMode != CullMode::None;
	if (force || cullEnabled != m_state.cullEnabled) { setCapability(GL_CULL_FACE, cullEnabled); m_state.cullEnabled = cullEnabled; }
	const GLenum cullFace = toGL(pipeline.rasterizer.cullMode);
	if (cullEnabled && (force || cullFace != m_state.cullFace)) { glCullFace(cullFace); m_state.cullFace = cullFace; }
	const GLenum frontFace = pipeline.rasterizer.frontFace == FrontFace::CounterClockwise ? GL_CCW : GL_CW;
	if (force || frontFace != m_state.frontFace) { glFrontFace(frontFace); m_state.frontFace = frontFace; }
	const GLenum polygonMode = pipeline.rasterizer.polygonMode == PolygonMode::Line ? GL_LINE : GL_FILL;
	if (force || polygonMode != m_state.polygonMode) { glPolygonMode(GL_FRONT_AND_BACK, polygonMode); m_state.polygonMode = polygonMode; }

	if (force || pipeline.depthStencil.depthTest != m_state.depthTest) { setCapability(GL_DEPTH_TEST, pipeline.depthStencil.depthTest); m_state.depthTest = pipeline.depthStencil.depthTest; }
	if (force) m_state.depthWrite = !pipeline.depthStencil.depthWrite;	// setDepthWrite'ı zorla
	setDepthWrite(pipeline.depthStencil.depthWrite);
	const GLenum depthFunc = toGL(pipeline.depthStencil.depthCompare);
	if (force || depthFunc != m_state.depthFunc) { glDepthFunc(depthFunc); m_state.depthFunc = depthFunc; }

	const BlendState& blend = pipeline.blend;
	if (force || blend.enabled != m_state.blendEnabled) { setCapability(GL_BLEND, blend.enabled); m_state.blendEnabled = blend.enabled; }
	if (blend.enabled) {
		const GLenum srcRGB = toGL(blend.srcColor), dstRGB = toGL(blend.dstColor), srcA = toGL(blend.srcAlpha), dstA = toGL(blend.dstAlpha);
		if (force || srcRGB != m_state.blendSrcRGB || dstRGB != m_state.blendDstRGB || srcA != m_state.blendSrcAlpha || dstA != m_state.blendDstAlpha) {
			glBlendFuncSeparate(srcRGB, dstRGB, srcA, dstA);
			m_state.blendSrcRGB = srcRGB; m_state.blendDstRGB = dstRGB; m_state.blendSrcAlpha = srcA; m_state.blendDstAlpha = dstA;
		}
		const GLenum opRGB = toGL(blend.colorOp), opA = toGL(blend.alphaOp);
		if (force || opRGB != m_state.blendOpRGB || opA != m_state.blendOpAlpha) {
			glBlendEquationSeparate(opRGB, opA);
			m_state.blendOpRGB = opRGB; m_state.blendOpAlpha = opA;
		}
	}
}

void GLCommandList::setDepthWrite(bool enabled) {
	if (enabled == m_state.depthWrite)
		return;
	glDepthMask(enabled ? GL_TRUE : GL_FALSE);
	m_state.depthWrite = enabled;
}

void GLCommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
	if (slot >= MaxVertexBuffers) {
		CATALYST_CORE_ERROR("setVertexBuffer: slot {0} >= {1}", slot, MaxVertexBuffers);
		return;
	}
	VertexBinding& binding = m_vertexBuffers[slot];
	if (binding.buffer == buffer && binding.offset == offset)
		return;
	binding = { buffer, offset };
	m_dirtyVertexBuffers |= 1u << slot;
}

void GLCommandList::setIndexBuffer(BufferHandle buffer, IndexType indexType, uint64_t offset) {
	if (m_indexBuffer == buffer && m_indexType == indexType && m_indexOffset == offset)
		return;
	if (m_indexBuffer != buffer)
		m_indexBufferDirty = true;
	m_indexBuffer = buffer;
	m_indexType = indexType;
	m_indexOffset = offset;
}

void GLCommandList::bindResourceSet(uint32_t set, ResourceSetHandle handle) {
	const ResourceSet* resourceSet = m_device.getResourceSet(handle);
	if (!resourceSet) {
		CATALYST_CORE_WARN("bindResourceSet: geçersiz ResourceSetHandle.");
		return;
	}
	for (const BufferBinding& binding : resourceSet->desc.buffers) {
		const Buffer* buffer = m_device.getBuffer(binding.buffer);
		if (!buffer || !buffer->native)
			continue;
		const GLuint id = static_cast<const GLBuffer&>(*buffer->native).id;
		const GLuint glBinding = GLSLBindings::uniformBuffer(set, binding.binding);
		if (binding.offset == 0 && binding.size == 0)
			glBindBufferBase(GL_UNIFORM_BUFFER, glBinding, id);
		else
			glBindBufferRange(GL_UNIFORM_BUFFER, glBinding, id, static_cast<GLintptr>(binding.offset),
				static_cast<GLsizeiptr>(binding.size ? binding.size : buffer->desc.size - binding.offset));
	}
}

void GLCommandList::pushConstantData(const void* data, uint32_t size, uint32_t offset) {
	if (offset + size > MaxPushConstantSize) {
		CATALYST_CORE_ERROR("pushConstants: {0}+{1} bayt, en fazla {2} olabilir.", offset, size, MaxPushConstantSize);
		return;
	}
	std::memcpy(m_pushConstants.data() + offset, data, size);
	m_pushConstantExtent = std::max(m_pushConstantExtent, offset + size);
	m_pushConstantsDirty = true;
}

void GLCommandList::setViewport(const Viewport& viewport) {
	// RHI: sol üst köşe orijin. GL: sol alt.
	const float y = static_cast<float>(m_targetHeight) - (viewport.y + viewport.height);
	glViewportIndexedf(0, viewport.x, y, viewport.width, viewport.height);
	glDepthRangeIndexed(0, viewport.minDepth, viewport.maxDepth);
}

void GLCommandList::setScissor(const Rect& scissor) {
	const GLint y = static_cast<GLint>(m_targetHeight) - (scissor.y + static_cast<GLint>(scissor.height));
	glScissorIndexed(0, scissor.x, y, static_cast<GLsizei>(scissor.width), static_cast<GLsizei>(scissor.height));
}

bool GLCommandList::prepareDraw() {
	if (!m_pipeline) {
		++m_stats.skippedDraws;
		return false;
	}

	// Vertex buffer'lar: format pipeline'ın VAO'sunda; buffer'lar burada bağlanır.
	for (uint32_t slot = 0; m_dirtyVertexBuffers != 0 && slot < MaxVertexBuffers; ++slot) {
		const uint32_t bit = 1u << slot;
		if (!(m_dirtyVertexBuffers & bit))
			continue;
		m_dirtyVertexBuffers &= ~bit;
		if (slot >= m_pipeline->strides.size())
			continue;
		const VertexBinding& binding = m_vertexBuffers[slot];
		glVertexArrayVertexBuffer(m_pipeline->vao, slot, nativeBufferId(m_device, binding.buffer),
			static_cast<GLintptr>(binding.offset), m_pipeline->strides[slot]);
	}
	if (m_indexBufferDirty) {
		glVertexArrayElementBuffer(m_pipeline->vao, nativeBufferId(m_device, m_indexBuffer));
		m_indexBufferDirty = false;
	}

	// Push constant'lar: frame'in upload ring'ine kopyalanır ve ayrılmış uniform binding'ine bağlanır.
	if (m_pushConstantsDirty) {
		const uint32_t size = std::max(m_pushConstantExtent, m_pipelinePushConstantSize);
		if (size > 0) {
			const GLBackend::UniformAllocation allocation = m_backend.allocateUniform(size);
			if (allocation.cpu)
				std::memcpy(allocation.cpu, m_pushConstants.data(), size);
			else
				glNamedBufferSubData(allocation.buffer, 0, size, m_pushConstants.data());
			glBindBufferRange(GL_UNIFORM_BUFFER, GLSLBindings::PushConstants, allocation.buffer, allocation.offset, size);
		}
		m_pushConstantsDirty = false;
	}
	return true;
}

void GLCommandList::countPrimitives(uint32_t count, uint32_t instanceCount) {
	++m_stats.drawCalls;
	switch (m_pipeline->topology) {
	case GL_TRIANGLES:      m_stats.triangles += count / 3 * instanceCount; break;
	case GL_TRIANGLE_STRIP: m_stats.triangles += (count >= 3 ? count - 2 : 0) * instanceCount; break;
	default: break;
	}
}

void GLCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
	if (!prepareDraw())
		return;
	glDrawArraysInstancedBaseInstance(m_pipeline->topology, static_cast<GLint>(firstVertex), static_cast<GLsizei>(vertexCount),
		static_cast<GLsizei>(instanceCount), firstInstance);
	countPrimitives(vertexCount, instanceCount);
}

void GLCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) {
	if (!prepareDraw())
		return;
	const bool u16 = m_indexType == IndexType::U16;
	const uint64_t byteOffset = m_indexOffset + static_cast<uint64_t>(firstIndex) * (u16 ? 2u : 4u);
	glDrawElementsInstancedBaseVertexBaseInstance(m_pipeline->topology, static_cast<GLsizei>(indexCount),
		u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, reinterpret_cast<const void*>(byteOffset),
		static_cast<GLsizei>(instanceCount), vertexOffset, firstInstance);
	countPrimitives(indexCount, instanceCount);
}

void GLCommandList::beginLabel(const char* name) {
	glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
}

void GLCommandList::endLabel() {
	glPopDebugGroup();
}
