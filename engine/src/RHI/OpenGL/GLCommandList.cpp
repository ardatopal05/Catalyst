#include "RHI/OpenGL/GLCommandList.h"
#include "RHI/OpenGL/GLBackend.h"
#include "RHI/CommandValidation.h"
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

	const GLTexture* nativeTexture(const Device& device, TextureHandle handle) {
		const Texture* texture = device.getTexture(handle);
		return (texture && texture->native) ? static_cast<const GLTexture*>(texture->native.get()) : nullptr;
	}
}

GLCommandList::GLCommandList(Device& device, GLBackend& backend) : m_device(device), m_backend(backend) {}

void GLCommandList::beginFrame() {
	// Push constant'ların bulunduğu ring bölgesi frame başında yeniden kullanılır: ilk çizimde yeniden gönderilsin.
	m_pushConstantsDirty = m_pushConstantExtent > 0;
}

void GLCommandList::beginRendering(const RenderingInfo& info) {
	m_inRendering = true;
	m_skipPass = true;
	++m_stats.renderPasses;

	if (info.colorAttachments.size() > MaxColorAttachments) {
		CATALYST_CORE_ERROR("beginRendering: en fazla {0} color attachment olabilir.", MaxColorAttachments);
		return;
	}
	size_t textureTargets = 0;
	for (const ColorAttachment& attachment : info.colorAttachments)
		textureTargets += attachment.texture.isValid() ? 1 : 0;
	const bool depthIsTexture = info.hasDepth && info.depthAttachment.texture.isValid();
	const bool toSwapchain = textureTargets == 0 && !depthIsTexture;
	if (!toSwapchain && (textureTargets != info.colorAttachments.size() || (info.hasDepth && !depthIsTexture))) {
		CATALYST_CORE_ERROR("beginRendering: swapchain ve texture hedefleri aynı pass'te kullanılamaz.");
		return;
	}

	uint32_t width = 0, height = 0;
	GLuint framebuffer = 0;
	m_depthHasStencil = false;
	if (toSwapchain) {
		width = m_backend.getSwapchainWidth();
		height = m_backend.getSwapchainHeight();
		m_depthHasStencil = hasStencil(m_backend.getSwapchainDepthFormat());
		++m_stats.swapchainPasses;
	}
	else {
		std::array<GLuint, MaxColorAttachments> colors{};
		const auto resolveTarget = [&](TextureHandle handle, GLuint& id) {
			const GLTexture* texture = nativeTexture(m_device, handle);
			const TextureDesc* desc = m_device.getTextureDesc(handle);
			if (!texture || !desc)
				return false;
			if (width == 0) {
				width = desc->width;
				height = desc->height;
			}
			else if (desc->width != width || desc->height != height) {
				CATALYST_CORE_ERROR("beginRendering: hedeflerin boyutları farklı ('{0}' {1}x{2}, beklenen {3}x{4}).",
					desc->debugName, desc->width, desc->height, width, height);
				return false;
			}
			id = texture->id;
			return true;
		};
		for (size_t i = 0; i < info.colorAttachments.size(); ++i) {
			if (!resolveTarget(info.colorAttachments[i].texture, colors[i]))
				return;
		}
		GLuint depth = 0;
		if (depthIsTexture) {
			if (!resolveTarget(info.depthAttachment.texture, depth))
				return;
			m_depthHasStencil = hasStencil(m_device.getTextureDesc(info.depthAttachment.texture)->format);
		}
		framebuffer = m_backend.getFramebuffer(std::span(colors.data(), info.colorAttachments.size()), depth, m_depthHasStencil);
		if (!framebuffer)
			return;
	}

	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
	m_framebuffer = framebuffer;
	m_flipY = toSwapchain;
	m_targetHeight = height;
	m_colorAttachmentCount = static_cast<uint32_t>(info.colorAttachments.size());
	m_skipPass = false;

	// Orijin (roadmap 2.6): render target'larda sol üst (glClipControl GL_UPPER_LEFT) -> 0. satır görüntünün üstü,
	// Vulkan/D3D12 ile aynı; texture olarak örneklenince v = 0 üst kenar olur. Swapchain'de GL'in varsayılan
	// framebuffer'ı sol alttan sunulduğu için GL_LOWER_LEFT kalır ve viewport/scissor y'si çevrilir.
	const bool upperLeft = !toSwapchain;
	if (upperLeft != m_state.upperLeftOrigin) {
		glClipControl(upperLeft ? GL_UPPER_LEFT : GL_LOWER_LEFT, GL_ZERO_TO_ONE);
		m_state.upperLeftOrigin = upperLeft;
	}
	// sRGB render target'lara yazarken linear -> sRGB kodlaması (Vulkan'da her zaman açık). Swapchain UNorm olduğu için
	// orada kapalı: bazı sürücüler varsayılan framebuffer'ı da sRGB sayıp kodlar.
	if (upperLeft != m_state.framebufferSRGB) {
		setCapability(GL_FRAMEBUFFER_SRGB, upperLeft);
		m_state.framebufferSRGB = upperLeft;
	}

	// Clear scissor'dan etkilenir: önce hedefin tamamına ayarla.
	setViewport({ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f });
	setScissor({ 0, 0, width, height });

	for (uint32_t i = 0; i < info.colorAttachments.size(); ++i) {
		const ColorAttachment& attachment = info.colorAttachments[i];
		if (attachment.loadOp != LoadOp::Clear)
			continue;
		const ClearColor& clear = attachment.clearColor;
		const TextureDesc* desc = toSwapchain ? nullptr : m_device.getTextureDesc(attachment.texture);
		if (desc && desc->format == Format::R32_UInt) {
			const GLuint color[4] = { static_cast<GLuint>(clear.r), static_cast<GLuint>(clear.g), static_cast<GLuint>(clear.b), static_cast<GLuint>(clear.a) };
			glClearNamedFramebufferuiv(framebuffer, GL_COLOR, static_cast<GLint>(i), color);
		}
		else if (desc && desc->format == Format::R32_SInt) {
			const GLint color[4] = { static_cast<GLint>(clear.r), static_cast<GLint>(clear.g), static_cast<GLint>(clear.b), static_cast<GLint>(clear.a) };
			glClearNamedFramebufferiv(framebuffer, GL_COLOR, static_cast<GLint>(i), color);
		}
		else {
			const GLfloat color[4] = { clear.r, clear.g, clear.b, clear.a };
			glClearNamedFramebufferfv(framebuffer, GL_COLOR, static_cast<GLint>(i), color);
		}
	}
	m_discardDepth = false;
	if (info.hasDepth) {
		if (info.depthAttachment.loadOp == LoadOp::Clear) {
			setDepthWrite(true);	// GL'de clear, depth yazma maskesine uyar
			if (m_depthHasStencil)
				glClearNamedFramebufferfi(framebuffer, GL_DEPTH_STENCIL, 0, info.depthAttachment.clearDepth, 0);
			else
				glClearNamedFramebufferfv(framebuffer, GL_DEPTH, 0, &info.depthAttachment.clearDepth);
		}
		m_discardDepth = info.depthAttachment.storeOp == StoreOp::DontCare;
	}
}

void GLCommandList::endRendering() {
	// StoreOp::DontCare: sürücüye içeriğin artık gerekmediğini söyle (tile-based GPU'larda bant genişliği kazancı).
	if (m_discardDepth && !m_skipPass) {
		GLenum attachment = GL_DEPTH;
		if (m_framebuffer != 0)
			attachment = m_depthHasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
		glInvalidateNamedFramebufferData(m_framebuffer, 1, &attachment);
	}
	m_inRendering = false;
	m_skipPass = false;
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
	m_samplersDirty = !native->samplers.empty();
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
	if (force || frontFace != m_state.frontFace) { m_state.frontFace = frontFace; applyFrontFace(); }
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

void GLCommandList::applyFrontFace() {
	// RHI'de yön, son görüntüde (NDC'de y yukarı) görülen sarılma yönüdür. GL, glClipControl(GL_UPPER_LEFT) ile y'yi
	// çevirse de yüz yönünü buna göre telafi eder (denendi: render target'larda ters çevirmek küpleri içten gösterdi);
	// bu yüzden iki orijinde de aynı değer kullanılır. Vulkan'da negatif viewport yüksekliği aynı sonucu verir (Faz 4).
	glFrontFace(m_state.frontFace);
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
	if (set >= MaxResourceSets) {
		CATALYST_CORE_ERROR("bindResourceSet: set {0} >= {1}", set, MaxResourceSets);
		return;
	}
	m_boundSets[set] = handle;
	m_samplersDirty = true;

	for (const TextureBinding& binding : resourceSet->desc.textures) {
		const GLTexture* texture = nativeTexture(m_device, binding.texture);
		const GLuint id = texture ? texture->id : 0;
		const uint32_t unit = GLSLBindings::texture(set, binding.binding);
		if (unit < m_boundTextures.size() && m_boundTextures[unit] != id) {
			glBindTextureUnit(unit, id);
			m_boundTextures[unit] = id;
		}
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
	// RHI: sol üst köşe orijin. Render target'larda GL_UPPER_LEFT ile aynı; swapchain'de GL sol alttan sayar.
	const float y = m_flipY ? static_cast<float>(m_targetHeight) - (viewport.y + viewport.height) : viewport.y;
	glViewportIndexedf(0, viewport.x, y, viewport.width, viewport.height);
	glDepthRangeIndexed(0, viewport.minDepth, viewport.maxDepth);
}

void GLCommandList::setScissor(const Rect& scissor) {
	const GLint y = m_flipY ? static_cast<GLint>(m_targetHeight) - (scissor.y + static_cast<GLint>(scissor.height)) : scissor.y;
	glScissorIndexed(0, scissor.x, y, static_cast<GLsizei>(scissor.width), static_cast<GLsizei>(scissor.height));
}

void GLCommandList::bindSamplers() {
	// HLSL'deki ayrı sampler'lar GL'de texture'ın birimine bağlanır (bkz. GLSLSamplerBinding).
	for (const GLSLSamplerBinding& binding : m_pipeline->samplers) {
		GLuint id = 0;
		if (binding.hasSampler && binding.samplerSet < MaxResourceSets) {
			if (const ResourceSet* resourceSet = m_device.getResourceSet(m_boundSets[binding.samplerSet])) {
				for (const SamplerBinding& samplerBinding : resourceSet->desc.samplers) {
					if (samplerBinding.binding != binding.samplerBinding)
						continue;
					const Sampler* sampler = m_device.getSampler(samplerBinding.sampler);
					if (sampler && sampler->native)
						id = static_cast<const GLSampler&>(*sampler->native).id;
					break;
				}
			}
		}
		if (binding.textureUnit < m_boundSamplers.size() && m_boundSamplers[binding.textureUnit] != id) {
			glBindSampler(binding.textureUnit, id);
			m_boundSamplers[binding.textureUnit] = id;
		}
	}
	m_samplersDirty = false;
}

void GLCommandList::onTextureDestroyed(GLuint id) {
	for (GLuint& bound : m_boundTextures)
		if (bound == id) bound = 0;
}

void GLCommandList::onSamplerDestroyed(GLuint id) {
	for (GLuint& bound : m_boundSamplers)
		if (bound == id) bound = 0;
}

bool GLCommandList::prepareDraw() {
	if (!m_pipeline || m_skipPass) {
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

	if (m_samplersDirty)
		bindSamplers();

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

bool GLCommandList::checkOutsideRendering(const char* command) const {
	// GL buna izin verir ama Vulkan/D3D12 vermez: aynı kod her backend'de aynı davransın.
	if (m_inRendering) {
		CATALYST_CORE_ERROR("{0}: render pass içinde (beginRendering/endRendering arasında) çağrılamaz.", command);
		return false;
	}
	return true;
}

void GLCommandList::copyBuffer(BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset, uint64_t size) {
	Validation::BufferCopy copy;
	if (!checkOutsideRendering("copyBuffer") || !Validation::bufferCopy(m_device, source, sourceOffset, destination, destinationOffset, size, copy))
		return;
	glCopyNamedBufferSubData(static_cast<const GLBuffer&>(*copy.source->native).id, static_cast<const GLBuffer&>(*copy.destination->native).id,
		static_cast<GLintptr>(sourceOffset), static_cast<GLintptr>(destinationOffset), static_cast<GLsizeiptr>(size));
	++m_stats.copies;
}

void GLCommandList::copyTextureToBuffer(TextureHandle source, uint32_t mipLevel, const TextureRegion& region, BufferHandle destination,
	uint64_t destinationOffset) {
	Validation::TextureBufferCopy copy;
	if (!checkOutsideRendering("copyTextureToBuffer")
		|| !Validation::textureBufferCopy(m_device, "copyTextureToBuffer", source, mipLevel, region, destination, destinationOffset, copy))
		return;
	const auto& texture = static_cast<const GLTexture&>(*copy.texture->native);
	const GLuint buffer = static_cast<const GLBuffer&>(*copy.buffer->native).id;
	// Render target'lar sol üst orijinle çizildiği için 0. satır görüntünün üstüdür: satır sırası Vulkan/D3D12 ile aynı.
	glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
	glGetTextureSubImage(texture.id, static_cast<GLint>(mipLevel), static_cast<GLint>(copy.region.x), static_cast<GLint>(copy.region.y), 0,
		static_cast<GLsizei>(copy.region.width), static_cast<GLsizei>(copy.region.height), 1, texture.format.format, texture.format.type,
		static_cast<GLsizei>(copy.byteSize), reinterpret_cast<void*>(static_cast<uintptr_t>(destinationOffset)));
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	++m_stats.copies;
}

void GLCommandList::copyBufferToTexture(BufferHandle source, uint64_t sourceOffset, TextureHandle destination, uint32_t mipLevel,
	const TextureRegion& region) {
	Validation::TextureBufferCopy copy;
	if (!checkOutsideRendering("copyBufferToTexture")
		|| !Validation::textureBufferCopy(m_device, "copyBufferToTexture", destination, mipLevel, region, source, sourceOffset, copy))
		return;
	const auto& texture = static_cast<const GLTexture&>(*copy.texture->native);
	const GLuint buffer = static_cast<const GLBuffer&>(*copy.buffer->native).id;
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
	glTextureSubImage2D(texture.id, static_cast<GLint>(mipLevel), static_cast<GLint>(copy.region.x), static_cast<GLint>(copy.region.y),
		static_cast<GLsizei>(copy.region.width), static_cast<GLsizei>(copy.region.height), texture.format.format, texture.format.type,
		reinterpret_cast<const void*>(static_cast<uintptr_t>(sourceOffset)));
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	++m_stats.copies;
}

void GLCommandList::beginLabel(const char* name) {
	glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
}

void GLCommandList::endLabel() {
	glPopDebugGroup();
}
