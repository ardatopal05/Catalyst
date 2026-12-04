#include "RHI/OpenGL/GLCommandList.h"
#include "RHI/OpenGL/GLBackend.h"
#include "RHI/CommandValidation.h"
#include "RHI/RHIDevice.h"
#include "RHI/ShaderCompiler.h"
#include "Core/Log/EngineLog.h"

#include <algorithm>
#include <cstring>
#include <format>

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

	const char* dimensionName(TextureDimension dimension) {
		switch (dimension) {
		case TextureDimension::Texture2D:        return "Texture2D";
		case TextureDimension::Texture2DArray:   return "Texture2DArray";
		case TextureDimension::TextureCube:      return "TextureCube";
		case TextureDimension::TextureCubeArray: return "TextureCubeArray";
		case TextureDimension::Texture3D:        return "Texture3D";
		}
		return "?";
	}

	// Shader'daki şekle uygun texture (gerekirse glTextureView); okunamıyorsa 0. Kurallar Vulkan backend'iyle aynı:
	// Texture2D dizinin/küpün subresource.baseLayer katmanını okur, küp/küp dizisi yalnızca küp texture'lardan, 3D yalnızca 3D'den.
	GLuint sampledTextureId(const GLTexture& texture, TextureDimension shaderDimension, const TextureSubresource& subresource) {
		if (subresource.baseMip >= texture.mipLevels || subresource.baseLayer >= texture.layers)
			return 0;
		const uint32_t baseMip = subresource.baseMip;
		const uint32_t mipCount = subresource.mipCount ? std::min(subresource.mipCount, texture.mipLevels - baseMip) : texture.mipLevels - baseMip;
		const uint32_t baseLayer = subresource.baseLayer;
		uint32_t layerCount = subresource.layerCount ? std::min(subresource.layerCount, texture.layers - baseLayer) : texture.layers - baseLayer;
		const bool volume = texture.dimension == TextureDimension::Texture3D;
		const bool cube = isCubeDimension(texture.dimension);
		switch (shaderDimension) {
		case TextureDimension::Texture2D:
			if (volume)
				return 0;
			layerCount = 1;
			break;
		case TextureDimension::Texture2DArray:
			if (volume)
				return 0;
			break;
		case TextureDimension::TextureCube:
		case TextureDimension::TextureCubeArray:
			if (!cube || baseLayer % 6 != 0 || layerCount < 6)
				return 0;
			layerCount = shaderDimension == TextureDimension::TextureCube ? 6 : layerCount - layerCount % 6;
			break;
		case TextureDimension::Texture3D:
			if (!volume)
				return 0;
			break;
		}
		return texture.getView(toGLTarget(shaderDimension), baseMip, mipCount, baseLayer, layerCount);
	}

	// glMemoryBarrier: shader'ın yazdığı (StorageReadWrite) veriyi sonraki kullanım için görünür yapan bitler. GL diğer
	// geçişleri (kopya, render target) kendisi senkronlar.
	GLbitfield memoryBarrierBits(ResourceState after) {
		switch (after) {
		case ResourceState::ShaderRead:
			return GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT | GL_UNIFORM_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT;
		case ResourceState::StorageReadWrite:
			return GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT;
		case ResourceState::ColorAttachment:
		case ResourceState::DepthAttachment:
		case ResourceState::DepthRead:
			return GL_FRAMEBUFFER_BARRIER_BIT;
		case ResourceState::CopySource:
		case ResourceState::CopyDest:
			return GL_TEXTURE_UPDATE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT | GL_PIXEL_BUFFER_BARRIER_BIT;
		case ResourceState::IndirectArgument:
			return GL_COMMAND_BARRIER_BIT;
		case ResourceState::VertexIndex:
			return GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_ELEMENT_ARRAY_BARRIER_BIT;
		case ResourceState::Undefined:
			break;
		}
		return 0;
	}
}

GLCommandList::GLCommandList(Device& device, GLBackend& backend) : m_device(device), m_backend(backend) {}

void GLCommandList::beginFrame(const GLuint* timestampQueries) {
	m_timestampQueries = timestampQueries;
	// Push constant'ların bulunduğu ring bölgesi frame başında yeniden kullanılır: ilk çizimde yeniden gönderilsin.
	m_pushConstantsDirty = m_pushConstantExtent > 0;
	m_pushConstantsUploaded = 0;
}

void GLCommandList::reportOnce(std::string message) {
	if (m_reported.insert(message).second)
		CATALYST_CORE_ERROR("{0}", message);
}

// --- Render pass ---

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
	if (info.hasDepth && info.depthAttachment.readOnly && info.depthAttachment.loadOp != LoadOp::Load) {
		CATALYST_CORE_ERROR("beginRendering: salt okunur derinlik (readOnly) yüklenmeli (LoadOp::Load).");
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
		std::array<GLBackend::Attachment, MaxColorAttachments> colors{};
		const auto resolveTarget = [&](TextureHandle handle, TextureUsage usage, const char* usageName, uint32_t mipLevel, uint32_t layer,
			GLBackend::Attachment& out) {
			const GLTexture* texture = nativeTexture(m_device, handle);
			const TextureDesc* desc = m_device.getTextureDesc(handle);
			if (!texture || !desc)
				return false;
			if (!hasFlag(desc->usage, usage)) {
				CATALYST_CORE_ERROR("beginRendering: '{0}' {1} kullanımıyla oluşturulmamış.", desc->debugName, usageName);
				return false;
			}
			if (mipLevel >= desc->mipLevels || layer >= desc->arrayLayers || desc->dimension == TextureDimension::Texture3D) {
				CATALYST_CORE_ERROR("beginRendering: '{0}' hedefinde mip {1} / katman {2} yok.", desc->debugName, mipLevel, layer);
				return false;
			}
			const uint32_t targetWidth = mipSize(desc->width, mipLevel), targetHeight = mipSize(desc->height, mipLevel);
			if (width == 0) {
				width = targetWidth;
				height = targetHeight;
			}
			else if (targetWidth != width || targetHeight != height) {
				CATALYST_CORE_ERROR("beginRendering: hedeflerin boyutları farklı ('{0}' {1}x{2}, beklenen {3}x{4}).",
					desc->debugName, targetWidth, targetHeight, width, height);
				return false;
			}
			out = { texture->id, texture->target, mipLevel, layer };
			return true;
		};
		for (size_t i = 0; i < info.colorAttachments.size(); ++i) {
			const ColorAttachment& attachment = info.colorAttachments[i];
			if (!resolveTarget(attachment.texture, TextureUsage::ColorAttachment, "ColorAttachment", attachment.mipLevel, attachment.arrayLayer, colors[i]))
				return;
		}
		GLBackend::Attachment depth;
		if (depthIsTexture) {
			const DepthAttachment& attachment = info.depthAttachment;
			if (!resolveTarget(attachment.texture, TextureUsage::DepthStencilAttachment, "DepthStencilAttachment", attachment.mipLevel,
				attachment.arrayLayer, depth))
				return;
			m_depthHasStencil = hasStencil(m_device.getTextureDesc(attachment.texture)->format);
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
	m_depthReadOnly = info.hasDepth && info.depthAttachment.readOnly;
	if (info.hasDepth) {
		if (info.depthAttachment.loadOp == LoadOp::Clear) {
			setDepthWrite(true);	// GL'de clear, depth yazma maskesine uyar
			if (m_depthHasStencil)
				glClearNamedFramebufferfi(framebuffer, GL_DEPTH_STENCIL, 0, info.depthAttachment.clearDepth, 0);
			else
				glClearNamedFramebufferfv(framebuffer, GL_DEPTH, 0, &info.depthAttachment.clearDepth);
		}
		m_discardDepth = info.depthAttachment.storeOp == StoreOp::DontCare && !m_depthReadOnly;
	}
	// Salt okunur derinlik: aynı pass'te örneklenebilsin diye (geri besleme döngüsü olmasın) yazma kapalı.
	if (m_depthReadOnly)
		setDepthWrite(false);
	else if (m_pipeline)
		setDepthWrite(m_pipeline->depthStencil.depthWrite);
}

void GLCommandList::endRendering() {
	// StoreOp::DontCare: sürücüye içeriğin artık gerekmediğini söyle (tile-based GPU'larda bant genişliği kazancı).
	if (m_discardDepth && !m_skipPass) {
		GLenum attachment = GL_DEPTH;
		if (m_framebuffer != 0)
			attachment = m_depthHasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
		glInvalidateNamedFramebufferData(m_framebuffer, 1, &attachment);
	}
	if (m_depthReadOnly && m_pipeline)
		setDepthWrite(m_pipeline->depthStencil.depthWrite);
	m_depthReadOnly = false;
	m_inRendering = false;
	m_skipPass = false;
}

// --- Bağlamalar ---

void GLCommandList::useProgram(GLuint program) {
	if (program != m_boundProgram) {
		glUseProgram(program);
		m_boundProgram = program;
	}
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
	m_resourcesDirty = true;
	++m_stats.pipelineChanges;

	useProgram(native->program);
	if (native->vao != m_boundVAO) {
		glBindVertexArray(native->vao);
		m_boundVAO = native->vao;
		// Vertex/index buffer bağlamaları VAO'nun durumudur: yeni VAO'ya hepsi yeniden uygulanmalı.
		m_dirtyVertexBuffers = (1u << MaxVertexBuffers) - 1;
		m_indexBufferDirty = true;
	}
	applyPipelineState(*native);
}

void GLCommandList::setComputePipeline(ComputePipelineHandle handle) {
	const ComputePipeline* pipeline = m_device.getComputePipeline(handle);
	const GLComputePipeline* native = (pipeline && pipeline->native) ? static_cast<const GLComputePipeline*>(pipeline->native.get()) : nullptr;
	if (native == m_computePipeline)
		return;
	m_computePipeline = native;
	if (!native)
		return;	// dispatch'ler atlanacak (shader henüz derlenemedi)
	m_computePushConstantSize = pipeline->pushConstantSize;
	m_resourcesDirty = true;
	++m_stats.pipelineChanges;
}

void GLCommandList::applyPipelineState(const GLPipeline& pipeline) {
	const bool force = !m_state.known;
	m_state.known = true;

	const RasterizerState& rasterizer = pipeline.rasterizer;
	const bool cullEnabled = rasterizer.cullMode != CullMode::None;
	if (force || cullEnabled != m_state.cullEnabled) { setCapability(GL_CULL_FACE, cullEnabled); m_state.cullEnabled = cullEnabled; }
	const GLenum cullFace = toGL(rasterizer.cullMode);
	if (cullEnabled && (force || cullFace != m_state.cullFace)) { glCullFace(cullFace); m_state.cullFace = cullFace; }
	const GLenum frontFace = rasterizer.frontFace == FrontFace::CounterClockwise ? GL_CCW : GL_CW;
	if (force || frontFace != m_state.frontFace) { m_state.frontFace = frontFace; applyFrontFace(); }
	const GLenum polygonMode = rasterizer.polygonMode == PolygonMode::Line ? GL_LINE : GL_FILL;
	if (force || polygonMode != m_state.polygonMode) { glPolygonMode(GL_FRONT_AND_BACK, polygonMode); m_state.polygonMode = polygonMode; }
	if (force || rasterizer.depthClamp != m_state.depthClamp) { setCapability(GL_DEPTH_CLAMP, rasterizer.depthClamp); m_state.depthClamp = rasterizer.depthClamp; }
	// Derinlik kaydırma: GL'de factor = eğim, units = sabit (Vulkan'daki depthBiasSlope/Constant).
	const bool polygonOffset = rasterizer.depthBiasConstant != 0.0f || rasterizer.depthBiasSlope != 0.0f;
	if (force || polygonOffset != m_state.polygonOffset) { setCapability(GL_POLYGON_OFFSET_FILL, polygonOffset); m_state.polygonOffset = polygonOffset; }
	if (polygonOffset && (force || rasterizer.depthBiasSlope != m_state.offsetSlope || rasterizer.depthBiasConstant != m_state.offsetConstant
		|| rasterizer.depthBiasClamp != m_state.offsetClamp)) {
		glPolygonOffsetClamp(rasterizer.depthBiasSlope, rasterizer.depthBiasConstant, rasterizer.depthBiasClamp);
		m_state.offsetSlope = rasterizer.depthBiasSlope;
		m_state.offsetConstant = rasterizer.depthBiasConstant;
		m_state.offsetClamp = rasterizer.depthBiasClamp;
	}

	if (force || pipeline.depthStencil.depthTest != m_state.depthTest) { setCapability(GL_DEPTH_TEST, pipeline.depthStencil.depthTest); m_state.depthTest = pipeline.depthStencil.depthTest; }
	const bool depthWrite = pipeline.depthStencil.depthWrite && !m_depthReadOnly;
	if (force) m_state.depthWrite = !depthWrite;	// setDepthWrite'ı zorla
	setDepthWrite(depthWrite);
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
	m_resourcesDirty = true;

	// cbuffer'lar set'e göre sabit noktalara bağlanır (programdan bağımsız): hemen.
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

// --- Kaynaklar ---

void GLCommandList::bindTextureUnit(uint32_t unit, GLuint id) {
	if (unit < m_boundTextures.size() && m_boundTextures[unit] != id) {
		glBindTextureUnit(unit, id);
		m_boundTextures[unit] = id;
	}
}

void GLCommandList::bindSamplers(const GLProgramResources& resources) {
	// HLSL'deki ayrı sampler'lar GL'de texture'ın birimine bağlanır (bkz. GLSLSamplerBinding).
	for (const GLSLSamplerBinding& binding : resources.samplers) {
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
}

bool GLCommandList::applyResources(const GLProgramResources& resources) {
	// Texture'lar: shader'daki şekle uygun görünüm, birimine. Bağlanmamış birim siyah okur.
	for (const GLProgramResources::Texture& slot : resources.textures) {
		GLuint id = 0;
		if (const ResourceSet* resourceSet = m_device.getResourceSet(m_boundSets[slot.set])) {
			for (const TextureBinding& binding : resourceSet->desc.textures) {
				if (binding.binding != slot.binding)
					continue;
				const Texture* texture = m_device.getTexture(binding.texture);
				if (texture && texture->native && hasFlag(texture->desc.usage, TextureUsage::Sampled)) {
					id = sampledTextureId(static_cast<const GLTexture&>(*texture->native), slot.dimension, binding.subresource);
					if (!id)
						reportOnce(std::format("ResourceSet '{}': t{} ('{}', {}, {} katman) shader'daki {} bildirimiyle okunamıyor.",
							resourceSet->desc.debugName, slot.binding, texture->desc.debugName, dimensionName(texture->desc.dimension),
							texture->desc.arrayLayers, dimensionName(slot.dimension)));
				}
				break;
			}
		}
		bindTextureUnit(slot.unit, id);
	}
	bindSamplers(resources);

	// StructuredBuffer (tN, yoksa sıfırlarla dolu yedek), RWStructuredBuffer ve RWTexture (uN, yoksa çağrı atlanır).
	for (const GLProgramResources::Storage& slot : resources.storage) {
		const ResourceSet* resourceSet = m_device.getResourceSet(m_boundSets[slot.set]);
		const std::string setName = resourceSet ? resourceSet->desc.debugName : std::string("(bağlanmamış)");
		if (slot.kind == GLSLStorageBinding::Kind::StorageTexture) {
			std::string problem = "bağlı değil";
			if (resourceSet) {
				for (const StorageTextureBinding& binding : resourceSet->desc.storageTextures) {
					if (binding.binding != slot.binding)
						continue;
					const Texture* texture = m_device.getTexture(binding.texture);
					if (!texture || !texture->native || !hasFlag(texture->desc.usage, TextureUsage::Storage)) {
						problem = "geçersiz ya da Storage kullanımlı değil";
						break;
					}
					if (texture->desc.format != slot.format) {
						problem = std::format("shader {} bekliyor, '{}' {}", getFormatName(slot.format), texture->desc.debugName,
							getFormatName(texture->desc.format));
						break;
					}
					const auto& glTexture = static_cast<const GLTexture&>(*texture->native);
					GLuint id = 0;
					GLboolean layered = GL_TRUE;
					if (slot.dimension == TextureDimension::Texture2D && glTexture.dimension == TextureDimension::Texture2D) {
						id = glTexture.id;
						layered = GL_FALSE;
					}
					else if (slot.dimension == TextureDimension::Texture2DArray && glTexture.dimension != TextureDimension::Texture3D) {
						// image2DArray: küplerin yüzleri katman olarak (2D dizi görünümü).
						id = glTexture.getView(GL_TEXTURE_2D_ARRAY, 0, glTexture.mipLevels, 0, glTexture.layers);
					}
					else if (slot.dimension == TextureDimension::Texture3D && glTexture.dimension == TextureDimension::Texture3D) {
						id = glTexture.id;
					}
					if (!id || binding.mipLevel >= glTexture.mipLevels) {
						problem = std::format("'{}' ({}) shader'daki RW{} bildirimiyle yazılamıyor", texture->desc.debugName,
							dimensionName(texture->desc.dimension), dimensionName(slot.dimension));
						break;
					}
					glBindImageTexture(slot.glBinding, id, static_cast<GLint>(binding.mipLevel), layered, 0, GL_READ_WRITE, glTexture.format.internalFormat);
					problem.clear();
					break;
				}
			}
			if (!problem.empty()) {
				reportOnce(std::format("ResourceSet '{}': shader'ın yazdığı u{} kullanılamıyor ({}); bu set'le yapılan çizim ve dispatch'ler atlanıyor.",
					setName, slot.binding, problem));
				return false;
			}
			continue;
		}

		const bool readOnly = slot.kind == GLSLStorageBinding::Kind::StructuredBuffer;
		const char registerType = readOnly ? 't' : 'u';
		std::string problem = "bağlı değil";
		if (resourceSet) {
			for (const BufferBinding& binding : readOnly ? resourceSet->desc.structuredBuffers : resourceSet->desc.storageBuffers) {
				if (binding.binding != slot.binding)
					continue;
				const Buffer* buffer = m_device.getBuffer(binding.buffer);
				if (!buffer || !buffer->native || !hasFlag(buffer->desc.usage, BufferUsage::Storage)) {
					problem = "geçersiz ya da Storage kullanımlı değil";
				}
				else if (binding.offset % static_cast<uint64_t>(m_backend.getStorageBufferAlignment()) != 0 || binding.offset >= buffer->desc.size) {
					problem = std::format("offset {} hizalı değil, {}'ün katı olmalı", binding.offset, m_backend.getStorageBufferAlignment());
				}
				else {
					const uint64_t size = binding.size ? std::min(binding.size, buffer->desc.size - binding.offset) : buffer->desc.size - binding.offset;
					glBindBufferRange(GL_SHADER_STORAGE_BUFFER, slot.glBinding, static_cast<const GLBuffer&>(*buffer->native).id,
						static_cast<GLintptr>(binding.offset), static_cast<GLsizeiptr>(size));
					problem.clear();
				}
				break;
			}
		}
		if (problem.empty())
			continue;
		if (readOnly) {
			glBindBufferBase(GL_SHADER_STORAGE_BUFFER, slot.glBinding, m_backend.getFallbackStorageBuffer());
			continue;
		}
		reportOnce(std::format("ResourceSet '{}': shader'ın yazdığı {}{} kullanılamıyor ({}); bu set'le yapılan çizim ve dispatch'ler atlanıyor.",
			setName, registerType, slot.binding, problem));
		return false;
	}
	return true;
}

void GLCommandList::onTextureDestroyed(GLuint id) {
	for (GLuint& bound : m_boundTextures)
		if (bound == id) bound = 0;
	m_resourcesDirty = true;
}

void GLCommandList::onSamplerDestroyed(GLuint id) {
	for (GLuint& bound : m_boundSamplers)
		if (bound == id) bound = 0;
}

void GLCommandList::flushPushConstants(uint32_t programSize) {
	// Push constant'lar: frame'in upload ring'ine kopyalanır ve ayrılmış uniform binding'ine bağlanır (grafik ve compute ortak).
	const uint32_t size = std::max(m_pushConstantExtent, programSize);
	if (!m_pushConstantsDirty && size <= m_pushConstantsUploaded)
		return;
	if (size > 0) {
		const GLBackend::UniformAllocation allocation = m_backend.allocateUniform(size);
		if (allocation.cpu)
			std::memcpy(allocation.cpu, m_pushConstants.data(), size);
		else
			glNamedBufferSubData(allocation.buffer, 0, size, m_pushConstants.data());
		glBindBufferRange(GL_UNIFORM_BUFFER, GLSLBindings::PushConstants, allocation.buffer, allocation.offset, size);
	}
	m_pushConstantsUploaded = size;
	m_pushConstantsDirty = false;
}

// --- Çizim ---

bool GLCommandList::prepareDraw() {
	if (!m_pipeline || m_skipPass || !m_inRendering) {
		++m_stats.skippedDraws;
		return false;
	}
	useProgram(m_pipeline->program);	// arada dispatch yapıldıysa compute programı bağlı olabilir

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

	if (m_resourcesDirty || m_appliedResources != &m_pipeline->resources) {
		if (!applyResources(m_pipeline->resources)) {
			++m_stats.skippedDraws;
			return false;
		}
		m_appliedResources = &m_pipeline->resources;
		m_resourcesDirty = false;
	}
	flushPushConstants(m_pipelinePushConstantSize);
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

void GLCommandList::recordDrawIndirect(bool indexed, BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	const char* command = indexed ? "drawIndexedIndirect" : "drawIndirect";
	uint64_t bytes = 0;
	if (drawCount == 0)
		return;
	if (!Validation::drawIndirectLayout(command, indexed, drawCount, stride, bytes)) {
		++m_stats.skippedDraws;
		return;
	}
	const Buffer* buffer = Validation::indirectArguments(m_device, command, arguments, offset, bytes);
	if (!buffer || (indexed && !Validation::indirectIndexOffset(command, m_indexOffset))) {
		++m_stats.skippedDraws;
		return;
	}
	if (!prepareDraw())
		return;
	const GLuint id = static_cast<const GLBuffer&>(*buffer->native).id;
	if (id != m_boundIndirectBuffer) {
		glBindBuffer(GL_DRAW_INDIRECT_BUFFER, id);
		m_boundIndirectBuffer = id;
	}
	const void* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(offset));
	if (indexed)
		glMultiDrawElementsIndirect(m_pipeline->topology, m_indexType == IndexType::U16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, at,
			static_cast<GLsizei>(drawCount), static_cast<GLsizei>(stride));
	else
		glMultiDrawArraysIndirect(m_pipeline->topology, at, static_cast<GLsizei>(drawCount), static_cast<GLsizei>(stride));
	m_stats.drawCalls += drawCount;
}

void GLCommandList::drawIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	recordDrawIndirect(false, arguments, offset, drawCount, stride);
}

void GLCommandList::drawIndexedIndirect(BufferHandle arguments, uint64_t offset, uint32_t drawCount, uint32_t stride) {
	recordDrawIndirect(true, arguments, offset, drawCount, stride);
}

// --- Compute ---

bool GLCommandList::prepareDispatch(const char* command) {
	if (!checkOutsideRendering(command))
		return false;
	if (!m_computePipeline) {
		++m_stats.skippedDraws;
		return false;
	}
	useProgram(m_computePipeline->program);
	if (m_resourcesDirty || m_appliedResources != &m_computePipeline->resources) {
		if (!applyResources(m_computePipeline->resources)) {
			++m_stats.skippedDraws;
			return false;
		}
		m_appliedResources = &m_computePipeline->resources;
		m_resourcesDirty = false;
	}
	flushPushConstants(m_computePushConstantSize);
	return true;
}

void GLCommandList::dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) {
	if (groupsX == 0 || groupsY == 0 || groupsZ == 0)
		return;
	const GLint* limits = m_backend.getMaxWorkGroupCount();
	if (groupsX > static_cast<uint32_t>(limits[0]) || groupsY > static_cast<uint32_t>(limits[1]) || groupsZ > static_cast<uint32_t>(limits[2])) {
		CATALYST_CORE_ERROR("dispatch: {0}x{1}x{2} grup, en fazla {3}x{4}x{5}.", groupsX, groupsY, groupsZ, limits[0], limits[1], limits[2]);
		return;
	}
	if (!prepareDispatch("dispatch"))
		return;
	glDispatchCompute(groupsX, groupsY, groupsZ);
	++m_stats.dispatches;
}

void GLCommandList::dispatchIndirect(BufferHandle arguments, uint64_t offset) {
	const Buffer* buffer = Validation::indirectArguments(m_device, "dispatchIndirect", arguments, offset, sizeof(DispatchIndirectArguments));
	if (!buffer || !prepareDispatch("dispatchIndirect"))
		return;
	glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, static_cast<const GLBuffer&>(*buffer->native).id);
	glDispatchComputeIndirect(static_cast<GLintptr>(offset));
	++m_stats.dispatches;
}

// --- Kaynak durumları ---

void GLCommandList::barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) {
	if (!checkOutsideRendering("barrier"))
		return;
	// GL düzen bilmez; yalnızca shader'ın yazdığı (StorageReadWrite) veriyi sonraki kullanıma görünür yapmak gerekir.
	GLbitfield bits = 0;
	for (const TextureBarrier& request : textures) {
		if (request.before == ResourceState::StorageReadWrite)
			bits |= memoryBarrierBits(request.after);
		++m_stats.barriers;
	}
	for (const BufferBarrier& request : buffers) {
		if (request.before == ResourceState::StorageReadWrite)
			bits |= memoryBarrierBits(request.after);
		++m_stats.barriers;
	}
	if (bits)
		glMemoryBarrier(bits);
}

// --- Kopyalar ---

bool GLCommandList::checkOutsideRendering(const char* command) const {
	// GL buna izin verir ama Vulkan/D3D12 vermez: aynı kod her backend'de aynı davransın.
	if (m_inRendering) {
		CATALYST_CORE_ERROR("{0}: render pass içinde (beginRendering/endRendering arasında) çağrılamaz.", command);
		return false;
	}
	return true;
}

void GLCommandList::fillBuffer(BufferHandle handle, uint64_t offset, uint64_t size, uint32_t value) {
	if (!checkOutsideRendering("fillBuffer"))
		return;
	const Buffer* buffer = Validation::fillBuffer(m_device, handle, offset, size);
	if (!buffer)
		return;
	const uint64_t range = size ? size : (buffer->desc.size - offset) / 4 * 4;
	glClearNamedBufferSubData(static_cast<const GLBuffer&>(*buffer->native).id, GL_R32UI, static_cast<GLintptr>(offset),
		static_cast<GLsizeiptr>(range), GL_RED_INTEGER, GL_UNSIGNED_INT, &value);
	++m_stats.copies;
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
	// z/depth: dizilerde katmanlar (küpte yüzler), 3D'de derinlik dilimleri.
	glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
	glGetTextureSubImage(texture.id, static_cast<GLint>(mipLevel), static_cast<GLint>(copy.region.x), static_cast<GLint>(copy.region.y),
		static_cast<GLint>(copy.region.z), static_cast<GLsizei>(copy.region.width), static_cast<GLsizei>(copy.region.height),
		static_cast<GLsizei>(copy.region.depth), texture.format.format, texture.format.type, static_cast<GLsizei>(copy.byteSize),
		reinterpret_cast<void*>(static_cast<uintptr_t>(destinationOffset)));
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
	texture.upload(mipLevel, copy.region, reinterpret_cast<const void*>(static_cast<uintptr_t>(sourceOffset)));
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	++m_stats.copies;
}

// --- Etiketler ve zaman ölçümü ---

void GLCommandList::beginLabel(const char* name) {
	glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
}

void GLCommandList::endLabel() {
	glPopDebugGroup();
}

void GLCommandList::writeTimestamp(uint32_t query) {
	// Önceki bütün komutlar bitince yazılır (Vulkan'daki ALL_COMMANDS zaman damgası gibi).
	if (m_timestampQueries)
		glQueryCounter(m_timestampQueries[query], GL_TIMESTAMP);
}
