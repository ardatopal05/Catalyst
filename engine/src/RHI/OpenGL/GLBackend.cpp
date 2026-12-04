#include "RHI/OpenGL/GLBackend.h"
#include "RHI/RHIDevice.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Platform/Window.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstring>
#include <string>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
#ifndef CATALYST_DIST
	const char* debugSourceName(GLenum source) {
		switch (source) {
		case GL_DEBUG_SOURCE_API:             return "API";
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   return "WindowSystem";
		case GL_DEBUG_SOURCE_SHADER_COMPILER: return "ShaderCompiler";
		case GL_DEBUG_SOURCE_THIRD_PARTY:     return "ThirdParty";
		case GL_DEBUG_SOURCE_APPLICATION:     return "Application";
		default:                              return "Other";
		}
	}

	void APIENTRY onGLDebugMessage(GLenum source, GLenum /*type*/, GLuint id, GLenum severity,
		GLsizei /*length*/, const GLchar* message, const void* /*userParam*/) {
		// NVIDIA 131154: "pixel transfer is synchronized with 3D rendering". Çizimden hemen sonra yapılan bir
		// texture -> buffer kopyası (copyTextureToBuffer, render testleri) çizimin bitmesini beklemek zorunda; hata değil.
		if (id == 131154)
			return;
		// NVIDIA 131218: "vertex shader is being recompiled based on GL state". Aynı program farklı formatlı hedeflere
		// (ör. editörün önizlemeleri, kimlik geçişi) ilk kez çizilince sürücü bir kez daha derler; bilgi amaçlı.
		if (id == 131218) {
			CATALYST_CORE_TRACE("OpenGL [{0}, id={1}]: {2}", debugSourceName(source), id, message);
			return;
		}
		switch (severity) {
		case GL_DEBUG_SEVERITY_HIGH:
			CATALYST_CORE_ERROR("OpenGL [{0}, id={1}]: {2}", debugSourceName(source), id, message);
			break;
		case GL_DEBUG_SEVERITY_MEDIUM:
		case GL_DEBUG_SEVERITY_LOW:
			CATALYST_CORE_WARN("OpenGL [{0}, id={1}]: {2}", debugSourceName(source), id, message);
			break;
		default:
			// GL_DEBUG_SEVERITY_NOTIFICATION: sürücünün bilgi mesajları; gürültü.
			break;
		}
	}
#endif

	void setLabel(GLenum identifier, GLuint name, const std::string& label) {
		if (!label.empty())
			glObjectLabel(identifier, name, static_cast<GLsizei>(label.size()), label.c_str());
	}

	GLuint compileStage(GLenum type, const std::string& source, const std::string& name) {
		const GLuint shader = glCreateShader(type);
		const char* text = source.c_str();
		glShaderSource(shader, 1, &text, nullptr);
		glCompileShader(shader);

		GLint success = 0;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
		if (!success) {
			GLint length = 0;
			glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
			std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
			glGetShaderInfoLog(shader, length, nullptr, log.data());
			CATALYST_CORE_ERROR("GL shader derlenemedi ({0}):\n{1}\n--- üretilen GLSL ---\n{2}", name, log.c_str(), source);
			glDeleteShader(shader);
			return 0;
		}
		setLabel(GL_SHADER, shader, name);
		return shader;
	}

	GLenum toGL(PrimitiveTopology topology) {
		switch (topology) {
		case PrimitiveTopology::TriangleList:  return GL_TRIANGLES;
		case PrimitiveTopology::TriangleStrip: return GL_TRIANGLE_STRIP;
		case PrimitiveTopology::LineList:      return GL_LINES;
		case PrimitiveTopology::LineStrip:     return GL_LINE_STRIP;
		case PrimitiveTopology::PointList:     return GL_POINTS;
		}
		return GL_TRIANGLES;
	}

	GLenum vertexBaseType(ShaderDataType type) {
		switch (type) {
		case ShaderDataType::Int: case ShaderDataType::Int2: case ShaderDataType::Int3: case ShaderDataType::Int4:
			return GL_INT;
		case ShaderDataType::UInt: case ShaderDataType::UInt2: case ShaderDataType::UInt3: case ShaderDataType::UInt4:
			return GL_UNSIGNED_INT;
		case ShaderDataType::UByte4Norm:
			return GL_UNSIGNED_BYTE;
		default:
			return GL_FLOAT;
		}
	}

	GLFormatInfo toGL(Format format) {
		switch (format) {
		case Format::R8_UNorm:           return { GL_R8, GL_RED, GL_UNSIGNED_BYTE };
		case Format::R8G8_UNorm:         return { GL_RG8, GL_RG, GL_UNSIGNED_BYTE };
		case Format::R8G8B8A8_UNorm:     return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE };
		case Format::R8G8B8A8_SRGB:      return { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE };
		case Format::B8G8R8A8_UNorm:     return { GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE };
		case Format::B8G8R8A8_SRGB:      return { GL_SRGB8_ALPHA8, GL_BGRA, GL_UNSIGNED_BYTE };
		case Format::R10G10B10A2_UNorm:  return { GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV };
		case Format::R11G11B10_Float:    return { GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV };
		case Format::R16_Float:          return { GL_R16F, GL_RED, GL_HALF_FLOAT };
		case Format::R16G16_Float:       return { GL_RG16F, GL_RG, GL_HALF_FLOAT };
		case Format::R16G16B16A16_Float: return { GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT };
		case Format::R32_Float:          return { GL_R32F, GL_RED, GL_FLOAT };
		case Format::R32G32_Float:       return { GL_RG32F, GL_RG, GL_FLOAT };
		case Format::R32G32B32_Float:    return { GL_RGB32F, GL_RGB, GL_FLOAT };
		case Format::R32G32B32A32_Float: return { GL_RGBA32F, GL_RGBA, GL_FLOAT };
		case Format::R32_UInt:           return { GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT };
		case Format::R32_SInt:           return { GL_R32I, GL_RED_INTEGER, GL_INT };
		case Format::D16_UNorm:          return { GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT };
		case Format::D32_Float:          return { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT };
		case Format::D24_UNorm_S8_UInt:  return { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 };
		case Format::SwapchainColor:
		case Format::SwapchainDepth:
		case Format::Unknown:            break;
		}
		return {};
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
		return GL_LEQUAL;
	}

	bool linkProgram(GLuint program, const std::string& name) {
		glLinkProgram(program);
		GLint linked = 0;
		glGetProgramiv(program, GL_LINK_STATUS, &linked);
		if (linked)
			return true;
		GLint length = 0;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
		glGetProgramInfoLog(program, length, nullptr, log.data());
		CATALYST_CORE_ERROR("GL pipeline '{0}' link edilemedi:\n{1}", name, log.c_str());
		return false;
	}

	// Shader reflection'ından programın kaynak tablosu.
	GLProgramResources buildResources(const CompiledShader& compiled) {
		GLProgramResources resources;
		resources.samplers = compiled.glslSamplers;
		for (const ResourceReflection& texture : compiled.reflection.textures)
			resources.textures.push_back({ GLSLBindings::texture(texture.set, texture.binding), texture.set, texture.binding, texture.dimension });
		for (const GLSLStorageBinding& binding : compiled.glslStorage) {
			GLProgramResources::Storage storage{ binding.kind, binding.set, binding.binding, binding.glBinding };
			if (binding.kind == GLSLStorageBinding::Kind::StorageTexture) {
				for (const ResourceReflection& texture : compiled.reflection.storageTextures) {
					if (texture.set == binding.set && texture.binding == binding.binding) {
						storage.dimension = texture.dimension;
						storage.format = texture.format;
						break;
					}
				}
			}
			resources.storage.push_back(storage);
		}
		return resources;
	}

	GLenum toGL(AddressMode mode) {
		switch (mode) {
		case AddressMode::Repeat:         return GL_REPEAT;
		case AddressMode::MirroredRepeat: return GL_MIRRORED_REPEAT;
		case AddressMode::ClampToEdge:    return GL_CLAMP_TO_EDGE;
		case AddressMode::ClampToBorder:  return GL_CLAMP_TO_BORDER;
		}
		return GL_REPEAT;
	}

	GLenum minFilter(Filter min, Filter mip) {
		if (min == Filter::Nearest)
			return mip == Filter::Nearest ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_LINEAR;
		return mip == Filter::Nearest ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR;
	}
}

GLenum Catalyst::RHI::toGLTarget(TextureDimension dimension) {
	switch (dimension) {
	case TextureDimension::Texture2D:        return GL_TEXTURE_2D;
	case TextureDimension::Texture2DArray:   return GL_TEXTURE_2D_ARRAY;
	case TextureDimension::TextureCube:      return GL_TEXTURE_CUBE_MAP;
	case TextureDimension::TextureCubeArray: return GL_TEXTURE_CUBE_MAP_ARRAY;
	case TextureDimension::Texture3D:        return GL_TEXTURE_3D;
	}
	return GL_TEXTURE_2D;
}

// --- Native nesneler ---

GLuint GLTexture::getView(GLenum viewTarget, uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount) const {
	if (viewTarget == target && baseMip == 0 && mipCount == mipLevels && baseLayer == 0 && layerCount == layers)
		return id;
	for (const CachedView& cached : m_views) {
		if (cached.target == viewTarget && cached.baseMip == baseMip && cached.mipCount == mipCount && cached.baseLayer == baseLayer
			&& cached.layerCount == layerCount)
			return cached.id;
	}
	// glTextureView adı hiç bağlanmamış olmalı: glCreateTextures değil glGenTextures.
	GLuint view = 0;
	glGenTextures(1, &view);
	glTextureView(view, viewTarget, id, format.internalFormat, baseMip, mipCount, baseLayer, layerCount);
	m_views.push_back({ viewTarget, baseMip, mipCount, baseLayer, layerCount, view });
	return view;
}

void GLTexture::upload(uint32_t mipLevel, const TextureRegion& region, const void* pixels) const {
	if (target == GL_TEXTURE_2D) {
		glTextureSubImage2D(id, static_cast<GLint>(mipLevel), static_cast<GLint>(region.x), static_cast<GLint>(region.y),
			static_cast<GLsizei>(region.width), static_cast<GLsizei>(region.height), format.format, format.type, pixels);
		return;
	}
	// Dizi, küp (DSA'da 6 katmanlı dizi gibi) ve 3D: z = katman / derinlik dilimi.
	glTextureSubImage3D(id, static_cast<GLint>(mipLevel), static_cast<GLint>(region.x), static_cast<GLint>(region.y), static_cast<GLint>(region.z),
		static_cast<GLsizei>(region.width), static_cast<GLsizei>(region.height), static_cast<GLsizei>(region.depth), format.format, format.type, pixels);
}

GLTexture::~GLTexture() {
	for (const CachedView& cached : m_views) {
		if (backend)
			backend->onTextureDestroyed(cached.id);
		glDeleteTextures(1, &cached.id);
	}
	if (!id)
		return;
	if (backend)
		backend->onTextureDestroyed(id);
	glDeleteTextures(1, &id);
}

GLSampler::~GLSampler() {
	if (!id)
		return;
	if (backend)
		backend->onSamplerDestroyed(id);
	glDeleteSamplers(1, &id);
}

// --- Fabrikalar ---

void Catalyst::RHI::applyOpenGLWindowHints() {
	glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	glfwWindowHint(GLFW_DEPTH_BITS, 24);
	glfwWindowHint(GLFW_STENCIL_BITS, 8);
#ifdef CATALYST_DEBUG
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
}

std::unique_ptr<Backend> Catalyst::RHI::createOpenGLBackend(Device& device, Window& window) {
	auto backend = std::make_unique<GLBackend>(device, window);
	if (!backend->isValid())
		return nullptr;
	return backend;
}

// --- GLBackend ---

GLBackend::GLBackend(Device& device, Window& window) : m_device(device), m_window(window.getGLFWWindow()) {
	CATALYST_PROFILE_FUNCTION();
	if (!m_window) {
		CATALYST_CORE_CRITICAL("OpenGL backend: geçersiz pencere.");
		return;
	}
	glfwMakeContextCurrent(m_window);
	if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
		CATALYST_CORE_CRITICAL("OpenGL backend: GL fonksiyonları yüklenemedi (GLAD).");
		return;
	}

	m_info.apiName = "OpenGL";
	m_info.apiVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	m_info.deviceName = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
	m_info.vendor = reinterpret_cast<const char*>(glGetString(GL_VENDOR));

#ifndef CATALYST_DIST
	glEnable(GL_DEBUG_OUTPUT);
	#ifdef CATALYST_DEBUG
	glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
	#endif
	glDebugMessageCallback(onGLDebugMessage, nullptr);
#endif

	// Koordinat konvansiyonu (roadmap 2.6): derinlik 0..1, Vulkan/D3D12 ile aynı projeksiyon matrisi.
	glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
	// Vulkan/D3D12'de scissor her zaman etkindir.
	glEnable(GL_SCISSOR_TEST);
	// Texture yüklemeleri sıkı paketlenmiş satırlar kullanır (RHI sözleşmesi).
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &m_maxAnisotropy);
	glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &m_storageAlignment);
	for (GLuint axis = 0; axis < 3; ++axis)
		glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_COUNT, axis, &m_maxWorkGroupCount[axis]);
	GLint imageUnits = 0, storageBindings = 0;
	glGetIntegerv(GL_MAX_IMAGE_UNITS, &imageUnits);
	glGetIntegerv(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, &storageBindings);
	if (imageUnits < static_cast<GLint>(MaxStorageResourcesPerSet) || storageBindings < static_cast<GLint>(MaxStructuredBuffersPerSet + MaxStorageResourcesPerSet))
		CATALYST_CORE_WARN("OpenGL: GPU'nun image birimi ({0}) ya da SSBO bağlama noktası ({1}) sayısı az; bazı compute shader'lar çalışmayabilir.",
			imageUnits, storageBindings);

	int framebufferWidth = 0, framebufferHeight = 0;
	glfwGetFramebufferSize(m_window, &framebufferWidth, &framebufferHeight);
	m_width = static_cast<uint32_t>(framebufferWidth);
	m_height = static_cast<uint32_t>(framebufferHeight);

	// Upload ring'i
	glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &m_uniformAlignment);
	const GLsizeiptr ringSize = static_cast<GLsizeiptr>(UploadRingBytesPerFrame) * MaxFramesInFlight;
	const GLbitfield mapFlags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
	glCreateBuffers(1, &m_uploadRing);
	glNamedBufferStorage(m_uploadRing, ringSize, nullptr, mapFlags);
	m_uploadRingMapped = static_cast<std::byte*>(glMapNamedBufferRange(m_uploadRing, 0, ringSize, mapFlags));
	setLabel(GL_BUFFER, m_uploadRing, "UploadRing");
	if (!m_uploadRingMapped) {
		CATALYST_CORE_CRITICAL("OpenGL backend: upload ring eşlenemedi.");
		return;
	}
	glCreateBuffers(1, &m_overflowUniformBuffer);
	glNamedBufferStorage(m_overflowUniformBuffer, MaxPushConstantSize, nullptr, GL_DYNAMIC_STORAGE_BIT);
	setLabel(GL_BUFFER, m_overflowUniformBuffer, "UploadRingOverflow");
	const std::vector<std::byte> zeros(64 * 1024);
	glCreateBuffers(1, &m_fallbackStorageBuffer);
	glNamedBufferStorage(m_fallbackStorageBuffer, static_cast<GLsizeiptr>(zeros.size()), zeros.data(), 0);
	setLabel(GL_BUFFER, m_fallbackStorageBuffer, "FallbackStorage");

	// GPU zaman ölçümü: yuva başına zaman damgası sorguları (GL 3.3'ten beri çekirdekte).
	for (FrameTimers& timers : m_timers)
		glCreateQueries(GL_TIMESTAMP, static_cast<GLsizei>(timers.queries.size()), timers.queries.data());
	m_info.gpuTimers = true;

	m_commandList = std::make_unique<GLCommandList>(device, *this);
	m_valid = true;
}

GLBackend::~GLBackend() {
	for (const FramebufferEntry& entry : m_framebuffers)
		glDeleteFramebuffers(1, &entry.fbo);
	m_framebuffers.clear();
	if (!m_valid && !m_uploadRing)
		return;
	for (GLsync& fence : m_frameFences) {
		if (fence) glDeleteSync(fence);
		fence = nullptr;
	}
	if (m_uploadRing) {
		if (m_uploadRingMapped)
			glUnmapNamedBuffer(m_uploadRing);
		glDeleteBuffers(1, &m_uploadRing);
	}
	if (m_overflowUniformBuffer)
		glDeleteBuffers(1, &m_overflowUniformBuffer);
	if (m_fallbackStorageBuffer)
		glDeleteBuffers(1, &m_fallbackStorageBuffer);
	for (FrameTimers& timers : m_timers)
		if (timers.queries[0])
			glDeleteQueries(static_cast<GLsizei>(timers.queries.size()), timers.queries.data());
	m_commandList.reset();
}

std::unique_ptr<NativeBuffer> GLBackend::createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) {
	auto buffer = std::make_unique<GLBuffer>();
	glCreateBuffers(1, &buffer->id);
	GLbitfield flags = GL_DYNAMIC_STORAGE_BIT;	// updateBuffer (glNamedBufferSubData) için
	if (desc.memory == MemoryType::Readback)
		flags |= GL_MAP_READ_BIT | GL_CLIENT_STORAGE_BIT;	// CPU'nun okuyacağı bellek: sürücü sistem belleğine koysun
	glNamedBufferStorage(buffer->id, static_cast<GLsizeiptr>(desc.size), nullptr, flags);
	if (!initialData.empty())
		glNamedBufferSubData(buffer->id, 0, static_cast<GLsizeiptr>(initialData.size()), initialData.data());
	setLabel(GL_BUFFER, buffer->id, desc.debugName);
	return buffer;
}

void GLBackend::updateBuffer(NativeBuffer& buffer, uint64_t offset, std::span<const std::byte> data) {
	glNamedBufferSubData(static_cast<GLBuffer&>(buffer).id, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(data.size()), data.data());
}

void GLBackend::readBuffer(const NativeBuffer& buffer, uint64_t offset, std::span<std::byte> destination) {
	glGetNamedBufferSubData(static_cast<const GLBuffer&>(buffer).id, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(destination.size()),
		destination.data());
}

std::unique_ptr<NativeTexture> GLBackend::createTexture(const TextureDesc& desc, std::span<const std::byte> mip0Data) {
	const GLFormatInfo format = toGL(desc.format);
	if (!format.internalFormat) {
		CATALYST_CORE_ERROR("GL texture '{0}': desteklenmeyen format.", desc.debugName);
		return nullptr;
	}
	auto texture = std::make_unique<GLTexture>();
	texture->backend = this;
	texture->format = format;
	texture->target = toGLTarget(desc.dimension);
	texture->dimension = desc.dimension;
	texture->mipLevels = desc.mipLevels;
	texture->layers = desc.arrayLayers;
	glCreateTextures(texture->target, 1, &texture->id);
	const auto levels = static_cast<GLsizei>(desc.mipLevels);
	const auto width = static_cast<GLsizei>(desc.width), height = static_cast<GLsizei>(desc.height);
	switch (desc.dimension) {
	case TextureDimension::Texture2D:
	case TextureDimension::TextureCube:
		glTextureStorage2D(texture->id, levels, format.internalFormat, width, height);
		break;
	case TextureDimension::Texture2DArray:
	case TextureDimension::TextureCubeArray:
		glTextureStorage3D(texture->id, levels, format.internalFormat, width, height, static_cast<GLsizei>(desc.arrayLayers));
		break;
	case TextureDimension::Texture3D:
		glTextureStorage3D(texture->id, levels, format.internalFormat, width, height, static_cast<GLsizei>(desc.depth));
		break;
	}
	setLabel(GL_TEXTURE, texture->id, desc.debugName);

	if (!mip0Data.empty()) {
		TextureRegion region;	// mip 0'ın tamamı: bütün katmanlar / dilimler
		resolveTextureRegion(desc, 0, region);
		texture->upload(0, region, mip0Data.data());
		if (desc.mipLevels > 1)
			glGenerateTextureMipmap(texture->id);
	}
	return texture;
}

void GLBackend::updateTexture(NativeTexture& nativeTexture, const TextureDesc& desc, uint32_t mipLevel, const TextureRegion& region,
	std::span<const std::byte> data) {
	auto& texture = static_cast<GLTexture&>(nativeTexture);
	texture.upload(mipLevel, region, data.data());
	if (mipLevel == 0 && desc.mipLevels > 1)
		glGenerateTextureMipmap(texture.id);
}

std::unique_ptr<NativeSampler> GLBackend::createSampler(const SamplerDesc& desc) {
	auto sampler = std::make_unique<GLSampler>();
	sampler->backend = this;
	glCreateSamplers(1, &sampler->id);
	const GLuint id = sampler->id;
	glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(minFilter(desc.minFilter, desc.mipFilter)));
	glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, desc.magFilter == Filter::Nearest ? GL_NEAREST : GL_LINEAR);
	glSamplerParameteri(id, GL_TEXTURE_WRAP_S, static_cast<GLint>(toGL(desc.addressU)));
	glSamplerParameteri(id, GL_TEXTURE_WRAP_T, static_cast<GLint>(toGL(desc.addressV)));
	glSamplerParameteri(id, GL_TEXTURE_WRAP_R, static_cast<GLint>(toGL(desc.addressW)));
	glSamplerParameterf(id, GL_TEXTURE_MIN_LOD, desc.minLod);
	glSamplerParameterf(id, GL_TEXTURE_MAX_LOD, desc.maxLod);
	glSamplerParameterf(id, GL_TEXTURE_LOD_BIAS, desc.mipLodBias);
	if (desc.maxAnisotropy > 1.0f)
		glSamplerParameterf(id, GL_TEXTURE_MAX_ANISOTROPY, std::min(desc.maxAnisotropy, m_maxAnisotropy));
	const GLfloat border[3][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1, 1 } };
	glSamplerParameterfv(id, GL_TEXTURE_BORDER_COLOR, border[static_cast<int>(desc.borderColor)]);
	// Karşılaştırmalı örnekleme (SamplerComparisonState / SampleCmp -> sampler2DShadow): gölge haritaları.
	if (desc.compareEnabled) {
		glSamplerParameteri(id, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
		glSamplerParameteri(id, GL_TEXTURE_COMPARE_FUNC, static_cast<GLint>(toGL(desc.compareOp)));
	}
	setLabel(GL_SAMPLER, id, desc.debugName);
	return sampler;
}

GLuint GLBackend::getFramebuffer(std::span<const Attachment> colors, const Attachment& depth, bool depthHasStencil) {
	for (const FramebufferEntry& entry : m_framebuffers) {
		if (entry.depth == depth && entry.colorCount == colors.size() && std::equal(colors.begin(), colors.end(), entry.colors.begin()))
			return entry.fbo;
	}

	FramebufferEntry entry;
	entry.colorCount = static_cast<uint32_t>(colors.size());
	std::copy(colors.begin(), colors.end(), entry.colors.begin());
	entry.depth = depth;
	glCreateFramebuffers(1, &entry.fbo);

	// 2D texture'da mip; dizi ve küpte mip + katman (küp yüzü).
	const auto attach = [&](GLenum point, const Attachment& attachment) {
		if (attachment.target == GL_TEXTURE_2D)
			glNamedFramebufferTexture(entry.fbo, point, attachment.texture, static_cast<GLint>(attachment.mipLevel));
		else
			glNamedFramebufferTextureLayer(entry.fbo, point, attachment.texture, static_cast<GLint>(attachment.mipLevel), static_cast<GLint>(attachment.layer));
	};
	std::array<GLenum, MaxColorAttachments> drawBuffers{};
	for (uint32_t i = 0; i < entry.colorCount; ++i) {
		attach(GL_COLOR_ATTACHMENT0 + i, colors[i]);
		drawBuffers[i] = GL_COLOR_ATTACHMENT0 + i;
	}
	if (depth.texture)
		attach(depthHasStencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, depth);
	if (entry.colorCount > 0)
		glNamedFramebufferDrawBuffers(entry.fbo, static_cast<GLsizei>(entry.colorCount), drawBuffers.data());
	else
		glNamedFramebufferDrawBuffer(entry.fbo, GL_NONE);

	const GLenum status = glCheckNamedFramebufferStatus(entry.fbo, GL_DRAW_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		CATALYST_CORE_ERROR("GL: framebuffer eksik (durum 0x{0:X}); render pass atlanıyor.", status);
		glDeleteFramebuffers(1, &entry.fbo);
		return 0;
	}
	m_framebuffers.push_back(entry);
	return entry.fbo;
}

void GLBackend::onTextureDestroyed(GLuint id) {
	// Bu texture'ı içeren FBO'lar artık geçersiz.
	std::erase_if(m_framebuffers, [&](const FramebufferEntry& entry) {
		bool uses = entry.depth.texture == id;
		for (uint32_t i = 0; i < entry.colorCount && !uses; ++i)
			uses = entry.colors[i].texture == id;
		if (uses)
			glDeleteFramebuffers(1, &entry.fbo);
		return uses;
	});
	if (m_commandList)
		m_commandList->onTextureDestroyed(id);
}

void GLBackend::onSamplerDestroyed(GLuint id) {
	if (m_commandList)
		m_commandList->onSamplerDestroyed(id);
}

std::unique_ptr<NativeShader> GLBackend::createShader(const ShaderDesc& desc, const CompiledShader& compiled) {
	const std::string name = desc.debugName.empty() ? desc.path : desc.debugName;
	auto shader = std::make_unique<GLShader>();
	shader->resources = buildResources(compiled);
	for (const CompiledShaderStage& stage : compiled.stages) {
		switch (stage.stage) {
		case ShaderStage::Vertex:
			shader->vertex = compileStage(GL_VERTEX_SHADER, stage.glsl, name + " (VS)");
			if (!shader->vertex) return nullptr;
			break;
		case ShaderStage::Fragment:
			shader->fragment = compileStage(GL_FRAGMENT_SHADER, stage.glsl, name + " (PS)");
			if (!shader->fragment) return nullptr;
			break;
		case ShaderStage::Compute:
			shader->compute = compileStage(GL_COMPUTE_SHADER, stage.glsl, name + " (CS)");
			if (!shader->compute) return nullptr;
			break;
		default:
			break;
		}
	}
	if (desc.isCompute() ? !shader->compute : (!shader->vertex || !shader->fragment)) {
		CATALYST_CORE_ERROR("GL shader '{0}': {1} gerekli.", name, desc.isCompute() ? "compute aşaması" : "vertex ve fragment aşaması");
		return nullptr;
	}
	return shader;
}

std::unique_ptr<NativePipeline> GLBackend::createGraphicsPipeline(const GraphicsPipelineDesc& desc, const NativeShader& nativeShader) {
	CATALYST_PROFILE_FUNCTION();
	const auto& shader = static_cast<const GLShader&>(nativeShader);
	if (!shader.vertex || !shader.fragment) {
		CATALYST_CORE_ERROR("GL pipeline '{0}': shader'ın vertex ve fragment aşaması yok.", desc.debugName);
		return nullptr;
	}
	auto pipeline = std::make_unique<GLPipeline>();

	// Program
	pipeline->program = glCreateProgram();
	glAttachShader(pipeline->program, shader.vertex);
	glAttachShader(pipeline->program, shader.fragment);
	const bool linked = linkProgram(pipeline->program, desc.debugName);
	glDetachShader(pipeline->program, shader.vertex);
	glDetachShader(pipeline->program, shader.fragment);
	if (!linked)
		return nullptr;
	setLabel(GL_PROGRAM, pipeline->program, desc.debugName);

	// Vertex formatı (DSA: format VAO'da, buffer'lar çizimde bağlanır -> Vulkan'daki vertex input state'in karşılığı)
	glCreateVertexArrays(1, &pipeline->vao);
	setLabel(GL_VERTEX_ARRAY, pipeline->vao, desc.debugName);
	GLuint location = 0;
	for (GLuint slot = 0; slot < desc.vertexLayouts.size(); ++slot) {
		const VertexLayout& layout = desc.vertexLayouts[slot];
		pipeline->strides.push_back(static_cast<GLsizei>(layout.getStride()));
		glVertexArrayBindingDivisor(pipeline->vao, slot, layout.getInputRate() == VertexInputRate::PerInstance ? 1 : 0);

		for (const VertexElement& element : layout) {
			const GLint components = static_cast<GLint>(element.getComponentCount());
			for (uint32_t column = 0; column < element.getLocationCount(); ++column) {
				const GLuint relativeOffset = element.offset + column * static_cast<uint32_t>(components) * 4u;
				glEnableVertexArrayAttrib(pipeline->vao, location);
				if (ShaderDataTypeIsInteger(element.type))
					glVertexArrayAttribIFormat(pipeline->vao, location, components, vertexBaseType(element.type), relativeOffset);
				else if (element.type == ShaderDataType::UByte4Norm)
					glVertexArrayAttribFormat(pipeline->vao, location, 4, GL_UNSIGNED_BYTE, GL_TRUE, relativeOffset);
				else
					glVertexArrayAttribFormat(pipeline->vao, location, components, GL_FLOAT, element.normalized ? GL_TRUE : GL_FALSE, relativeOffset);
				glVertexArrayAttribBinding(pipeline->vao, location, slot);
				++location;
			}
		}
	}

	pipeline->resources = shader.resources;
	pipeline->topology = toGL(desc.topology);
	pipeline->rasterizer = desc.rasterizer;
	pipeline->depthStencil = desc.depthStencil;
	pipeline->blend = desc.blend;
	return pipeline;
}

std::unique_ptr<NativeComputePipeline> GLBackend::createComputePipeline(const ComputePipelineDesc& desc, const NativeShader& nativeShader) {
	CATALYST_PROFILE_FUNCTION();
	const auto& shader = static_cast<const GLShader&>(nativeShader);
	if (!shader.compute) {
		CATALYST_CORE_ERROR("GL compute pipeline '{0}': shader'ın compute aşaması yok.", desc.debugName);
		return nullptr;
	}
	auto pipeline = std::make_unique<GLComputePipeline>();
	pipeline->program = glCreateProgram();
	glAttachShader(pipeline->program, shader.compute);
	const bool linked = linkProgram(pipeline->program, desc.debugName);
	glDetachShader(pipeline->program, shader.compute);
	if (!linked)
		return nullptr;
	setLabel(GL_PROGRAM, pipeline->program, desc.debugName);
	pipeline->resources = shader.resources;
	return pipeline;
}

std::unique_ptr<NativeResourceSet> GLBackend::createResourceSet(const ResourceSetDesc&) {
	return std::make_unique<GLResourceSet>();
}

CommandList& GLBackend::beginFrame(uint32_t frameSlot) {
	CATALYST_PROFILE_FUNCTION();
	m_frameSlot = frameSlot;
	m_uploadOffset = 0;

	// Bu yuvanın ring bölgesini en son kullanan frame'in GPU'da bitmesini bekle.
	if (GLsync& fence = m_frameFences[frameSlot]) {
		CATALYST_PROFILE_SCOPE("GL::WaitFrameFence");
		GLenum result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
		while (result == GL_TIMEOUT_EXPIRED)
			result = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1'000'000);	// 1 ms
		glDeleteSync(fence);
		fence = nullptr;
	}
	resolveTimers(m_timers[frameSlot]);

	m_commandList->resetTimers(true);
	m_commandList->beginFrame(m_timers[frameSlot].queries.data());
	return *m_commandList;
}

void GLBackend::resolveTimers(FrameTimers& timers) {
	// Yuvanın fence'i beklendi: frame'in zaman damgaları hazır.
	if (!timers.pending)
		return;
	timers.pending = false;
	const uint32_t count = timers.count;
	timers.count = 0;
	if (count == 0) {
		m_gpuTimings.clear();
		return;
	}
	std::array<GLuint64, MaxGpuTimersPerFrame * 2> values;
	for (uint32_t i = 0; i < count; ++i)
		glGetQueryObjectui64v(timers.queries[i], GL_QUERY_RESULT, &values[i]);
	m_gpuTimings.resize(timers.zones.size());
	for (size_t i = 0; i < timers.zones.size(); ++i) {
		const GpuTimerZone& zone = timers.zones[i];
		GpuTiming& timing = m_gpuTimings[i];
		timing.name = zone.name;
		timing.depth = zone.depth;
		timing.milliseconds = 0.0;
		if (zone.endQuery != zone.beginQuery && zone.endQuery < count && values[zone.endQuery] >= values[zone.beginQuery])
			timing.milliseconds = static_cast<double>(values[zone.endQuery] - values[zone.beginQuery]) * 1e-6;	// ns -> ms
	}
}

void GLBackend::endFrame() {
	FrameTimers& timers = m_timers[m_frameSlot];
	std::swap(timers.zones, m_commandList->getTimerZones());
	timers.count = m_commandList->getTimerQueryCount();
	timers.pending = true;
	m_frameFences[m_frameSlot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	CATALYST_PROFILE_SCOPE("GL::Present");
	glfwSwapBuffers(m_window);
}

void GLBackend::waitIdle() {
	glFinish();
}

void GLBackend::setVSync(bool enabled) {
	glfwSwapInterval(enabled ? 1 : 0);
}

void GLBackend::resizeSwapchain(uint32_t width, uint32_t height) {
	// GL'in varsayılan framebuffer'ı pencereyle birlikte kendiliğinden boyutlanır; boyutu yalnızca kaydet.
	m_width = width;
	m_height = height;
}

GLBackend::UniformAllocation GLBackend::allocateUniform(uint32_t size) {
	const uint32_t alignment = static_cast<uint32_t>(m_uniformAlignment);
	const uint32_t alignedOffset = (m_uploadOffset + alignment - 1) / alignment * alignment;
	if (alignedOffset + size > UploadRingBytesPerFrame) {
		if (!m_overflowReported) {
			CATALYST_CORE_ERROR("OpenGL backend: frame başına upload ring'i ({0} MB) doldu; yavaş yola düşülüyor.", UploadRingBytesPerFrame / (1024 * 1024));
			m_overflowReported = true;
		}
		return { m_overflowUniformBuffer, 0, nullptr };
	}
	m_uploadOffset = alignedOffset + size;
	const uint64_t ringOffset = static_cast<uint64_t>(m_frameSlot) * UploadRingBytesPerFrame + alignedOffset;
	return { m_uploadRing, static_cast<GLintptr>(ringOffset), m_uploadRingMapped + ringOffset };
}
