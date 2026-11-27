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
		default:
			return GL_FLOAT;
		}
	}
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

	m_commandList = std::make_unique<GLCommandList>(device, *this);
	m_valid = true;
}

GLBackend::~GLBackend() {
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
	m_commandList.reset();
}

std::unique_ptr<NativeBuffer> GLBackend::createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) {
	auto buffer = std::make_unique<GLBuffer>();
	glCreateBuffers(1, &buffer->id);
	GLbitfield flags = GL_DYNAMIC_STORAGE_BIT;	// updateBuffer (glNamedBufferSubData) için
	if (desc.memory == MemoryType::Readback)
		flags |= GL_MAP_READ_BIT;
	glNamedBufferStorage(buffer->id, static_cast<GLsizeiptr>(desc.size), nullptr, flags);
	if (!initialData.empty())
		glNamedBufferSubData(buffer->id, 0, static_cast<GLsizeiptr>(initialData.size()), initialData.data());
	setLabel(GL_BUFFER, buffer->id, desc.debugName);
	return buffer;
}

void GLBackend::updateBuffer(NativeBuffer& buffer, uint64_t offset, std::span<const std::byte> data) {
	glNamedBufferSubData(static_cast<GLBuffer&>(buffer).id, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(data.size()), data.data());
}

std::unique_ptr<NativeShader> GLBackend::createShader(const ShaderDesc& desc, const CompiledShader& compiled) {
	const std::string name = desc.debugName.empty() ? desc.path : desc.debugName;
	auto shader = std::make_unique<GLShader>();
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
		default:
			break;
		}
	}
	if (!shader->vertex || !shader->fragment) {
		CATALYST_CORE_ERROR("GL shader '{0}': vertex ve fragment aşaması gerekli.", name);
		return nullptr;
	}
	return shader;
}

std::unique_ptr<NativePipeline> GLBackend::createGraphicsPipeline(const GraphicsPipelineDesc& desc, const NativeShader& nativeShader) {
	CATALYST_PROFILE_FUNCTION();
	const auto& shader = static_cast<const GLShader&>(nativeShader);
	auto pipeline = std::make_unique<GLPipeline>();

	// Program
	pipeline->program = glCreateProgram();
	glAttachShader(pipeline->program, shader.vertex);
	glAttachShader(pipeline->program, shader.fragment);
	glLinkProgram(pipeline->program);
	glDetachShader(pipeline->program, shader.vertex);
	glDetachShader(pipeline->program, shader.fragment);

	GLint linked = 0;
	glGetProgramiv(pipeline->program, GL_LINK_STATUS, &linked);
	if (!linked) {
		GLint length = 0;
		glGetProgramiv(pipeline->program, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
		glGetProgramInfoLog(pipeline->program, length, nullptr, log.data());
		CATALYST_CORE_ERROR("GL pipeline '{0}' link edilemedi:\n{1}", desc.debugName, log.c_str());
		return nullptr;
	}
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
				else
					glVertexArrayAttribFormat(pipeline->vao, location, components, GL_FLOAT, element.normalized ? GL_TRUE : GL_FALSE, relativeOffset);
				glVertexArrayAttribBinding(pipeline->vao, location, slot);
				++location;
			}
		}
	}

	pipeline->topology = toGL(desc.topology);
	pipeline->rasterizer = desc.rasterizer;
	pipeline->depthStencil = desc.depthStencil;
	pipeline->blend = desc.blend;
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

	m_commandList->beginFrame();
	return *m_commandList;
}

void GLBackend::endFrame() {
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
