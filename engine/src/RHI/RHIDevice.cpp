#include "RHI/RHIDevice.h"
#include "RHI/CommandList.h"
#include "RHI/RHIBackend.h"
#include "RHI/RHIResources.h"
#include "Core/Assert.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#include <algorithm>
#include <cstring>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	constexpr auto HotReloadCheckInterval = std::chrono::milliseconds(500);

	// Dosya o an yoksa (editör kaydederken silip yeniden yazıyorsa) exception yerine min() döner.
	std::filesystem::file_time_type lastWriteTimeOrMin(const std::filesystem::path& path) {
		std::error_code ec;
		auto time = std::filesystem::last_write_time(path, ec);
		return ec ? std::filesystem::file_time_type::min() : time;
	}

	const std::string& displayName(const std::string& debugName, const std::string& fallback) {
		return debugName.empty() ? fallback : debugName;
	}
}

// --- Statik ---

void Device::applyWindowHints(GraphicsAPI api) {
	switch (api) {
	case GraphicsAPI::OpenGL: applyOpenGLWindowHints(); break;
	case GraphicsAPI::Vulkan:
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		break;
	}
}

bool Device::isSupported(GraphicsAPI api) {
	return api == GraphicsAPI::OpenGL;
}

// --- Yaşam döngüsü ---

Device::Device(GraphicsAPI api, Window& window) {
	CATALYST_PROFILE_FUNCTION();
	const std::filesystem::path cacheDirectory = FileSystem::resolve("project://Library/ShaderCache");
	m_shaderCompiler.setCacheDirectory(cacheDirectory);
	attachBackend(api, window);
}

Device::~Device() {
	releaseBackend();
	m_resourceSets.clear();
	m_pipelines.clear();
	m_shaders.clear();
	m_buffers.clear();
}

const DeviceInfo& Device::getInfo() const {
	static const DeviceInfo empty;
	return m_backend ? m_backend->getInfo() : empty;
}

Format Device::getSwapchainFormat() const {
	return m_backend ? m_backend->getSwapchainFormat() : Format::Unknown;
}

Format Device::getSwapchainDepthFormat() const {
	return m_backend ? m_backend->getSwapchainDepthFormat() : Format::Unknown;
}

// --- Buffer ---

BufferHandle Device::createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) {
	if (desc.size == 0) {
		CATALYST_CORE_ERROR("createBuffer('{0}'): boyut 0 olamaz.", desc.debugName);
		return {};
	}
	if (initialData.size() > desc.size) {
		CATALYST_CORE_ERROR("createBuffer('{0}'): başlangıç verisi ({1} bayt) buffer'dan ({2} bayt) büyük.", desc.debugName, initialData.size(), desc.size);
		return {};
	}

	auto buffer = std::make_unique<Buffer>();
	buffer->desc = desc;
	// Upload buffer'ları her frame yeniden yazıldığı için kopyası tutulmaz.
	if (desc.recreatePolicy == RecreatePolicy::RetainInitialData && desc.memory == MemoryType::GPUOnly && !initialData.empty())
		buffer->retainedData.assign(initialData.begin(), initialData.end());
	if (m_backend)
		buffer->native = m_backend->createBuffer(desc, initialData);
	return m_buffers.add(std::move(buffer));
}

void Device::updateBuffer(BufferHandle handle, std::span<const std::byte> data, uint64_t offset) {
	Buffer* buffer = m_buffers.resolve(handle);
	if (!buffer) {
		CATALYST_CORE_WARN("updateBuffer: geçersiz BufferHandle.");
		return;
	}
	if (offset + data.size() > buffer->desc.size) {
		CATALYST_CORE_ERROR("updateBuffer('{0}'): yazma ({1}+{2}) buffer boyutunu ({3}) aşıyor.", buffer->desc.debugName, offset, data.size(), buffer->desc.size);
		return;
	}
	// Tutulan kopya, sonradan yapılan güncellemelerle de senkron kalmalı (yeniden oluşturmada son hali yüklensin).
	if (buffer->desc.recreatePolicy == RecreatePolicy::RetainInitialData && buffer->desc.memory == MemoryType::GPUOnly) {
		if (buffer->retainedData.size() < buffer->desc.size)
			buffer->retainedData.resize(buffer->desc.size);
		std::memcpy(buffer->retainedData.data() + offset, data.data(), data.size());
	}
	if (buffer->native)
		m_backend->updateBuffer(*buffer->native, offset, data);
}

void Device::destroyBuffer(BufferHandle handle) {
	std::unique_ptr<Buffer> buffer = m_buffers.take(handle);
	if (buffer && buffer->native)
		deferDestroy(std::move(buffer->native));
}

// --- Shader ---

ShaderHandle Device::createShader(const ShaderDesc& desc) {
	auto shader = std::make_unique<Shader>();
	shader->desc = desc;
	shader->sourcePath = FileSystem::resolve(desc.path);
	shader->lastWriteTime = lastWriteTimeOrMin(shader->sourcePath);
	if (m_backend)
		compileShader(*shader);
	return m_shaders.add(std::move(shader));
}

void Device::destroyShader(ShaderHandle handle) {
	std::unique_ptr<Shader> shader = m_shaders.take(handle);
	if (shader && shader->native)
		deferDestroy(std::move(shader->native));
}

const ShaderReflection* Device::getShaderReflection(ShaderHandle handle) const {
	const Shader* shader = m_shaders.resolve(handle);
	return shader ? &shader->reflection : nullptr;
}

bool Device::compileShader(Shader& shader) {
	CATALYST_PROFILE_FUNCTION();
	const std::string& name = displayName(shader.desc.debugName, shader.desc.path);

	ShaderCompileResult result = m_shaderCompiler.compile(shader.sourcePath, shader.desc, m_backend->getShaderTarget());
	if (!result.success) {
		CATALYST_CORE_ERROR("Shader derlenemedi ({0}):\n{1}", name, result.errors);
		return false;
	}

	std::unique_ptr<NativeShader> native = m_backend->createShader(shader.desc, result.shader);
	if (!native)
		return false;	// backend hatayı log'ladı

	if (shader.native)
		deferDestroy(std::move(shader.native));
	shader.native = std::move(native);
	shader.reflection = std::move(result.shader.reflection);
	CATALYST_CORE_TRACE("Shader hazır: {0} ({1} aşama önbellekten)", name, result.stagesFromCache);
	return true;
}

// --- Pipeline ---

PipelineHandle Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
	auto pipeline = std::make_unique<GraphicsPipeline>();
	pipeline->desc = desc;
	if (m_backend)
		createPipelineNative(*pipeline);
	return m_pipelines.add(std::move(pipeline));
}

void Device::destroyPipeline(PipelineHandle handle) {
	std::unique_ptr<GraphicsPipeline> pipeline = m_pipelines.take(handle);
	if (pipeline && pipeline->native)
		deferDestroy(std::move(pipeline->native));
}

void Device::createPipelineNative(GraphicsPipeline& pipeline) {
	const std::string& name = displayName(pipeline.desc.debugName, "pipeline");
	const Shader* shader = m_shaders.resolve(pipeline.desc.shader);
	if (!shader) {
		CATALYST_CORE_ERROR("Pipeline '{0}': geçersiz ShaderHandle.", name);
		return;
	}
	if (!shader->native)
		return;	// shader derlenemedi; düzeltilince hot reload pipeline'ı yeniden kurar

	// Vertex girdileri: layout'ların sağladığı konumlar shader'ın beklediği bütün girdileri kapsamalı ve
	// (eleman adı verilmişse) her konumdaki semantik eşleşmeli. Sıra hatası sessizce bozuk görüntü üretmesin.
	std::vector<const VertexElement*> elementAtLocation;
	for (const VertexLayout& layout : pipeline.desc.vertexLayouts)
		for (const VertexElement& element : layout)
			for (uint32_t column = 0; column < element.getLocationCount(); ++column)
				elementAtLocation.push_back(&element);
	for (const VertexInputReflection& input : shader->reflection.vertexInputs) {
		if (input.location >= elementAtLocation.size()) {
			CATALYST_CORE_ERROR("Pipeline '{0}': shader {1}. konumda '{2}' girdisini bekliyor ama vertex layout'u yalnızca {3} konum sağlıyor.",
				name, input.location, input.name, elementAtLocation.size());
			continue;
		}
		const VertexElement& element = *elementAtLocation[input.location];
		if (!element.name.empty() && element.name != input.name)
			CATALYST_CORE_WARN("Pipeline '{0}': {1}. konumda shader '{2}' bekliyor, vertex layout'ta '{3}' var (sıra yanlış olabilir).",
				name, input.location, input.name, element.name);
	}

	std::unique_ptr<NativePipeline> native = m_backend->createGraphicsPipeline(pipeline.desc, *shader->native);
	if (!native)
		return;	// eski native (varsa) çalışmaya devam eder

	if (pipeline.native)
		deferDestroy(std::move(pipeline.native));
	pipeline.native = std::move(native);
	pipeline.pushConstantSize = shader->reflection.pushConstantSize;
}

// --- Resource set ---

ResourceSetHandle Device::createResourceSet(const ResourceSetDesc& desc) {
	for (const BufferBinding& binding : desc.buffers) {
		if (!m_buffers.isValid(binding.buffer))
			CATALYST_CORE_ERROR("ResourceSet '{0}': binding {1} geçersiz bir buffer'a işaret ediyor.", desc.debugName, binding.binding);
	}
	auto resourceSet = std::make_unique<ResourceSet>();
	resourceSet->desc = desc;
	if (m_backend)
		resourceSet->native = m_backend->createResourceSet(desc);
	return m_resourceSets.add(std::move(resourceSet));
}

void Device::destroyResourceSet(ResourceSetHandle handle) {
	std::unique_ptr<ResourceSet> resourceSet = m_resourceSets.take(handle);
	if (resourceSet && resourceSet->native)
		deferDestroy(std::move(resourceSet->native));
}

// --- Frame ---

CommandList& Device::beginFrame() {
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(m_backend, "beginFrame: backend yok.");
	CATALYST_CORE_ASSERT(!m_inFrame, "beginFrame iki kez çağrıldı (endFrame eksik).");

	++m_frameNumber;
	processDeferredDestroys(false);

	const auto now = std::chrono::steady_clock::now();
	if (now - m_lastHotReloadCheck >= HotReloadCheckInterval) {
		m_lastHotReloadCheck = now;
		checkShaderHotReload();
	}

	m_inFrame = true;
	m_commandList = &m_backend->beginFrame(static_cast<uint32_t>(m_frameNumber % MaxFramesInFlight));
	m_commandList->resetStats();
	return *m_commandList;
}

void Device::endFrame() {
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(m_inFrame, "endFrame: beginFrame çağrılmadı.");
	m_lastFrameStats = m_commandList->getStats();
	m_backend->endFrame();
	m_inFrame = false;
	m_commandList = nullptr;
}

CommandList& Device::getCommandList() {
	CATALYST_CORE_ASSERT(m_inFrame && m_commandList, "getCommandList yalnızca beginFrame/endFrame arasında kullanılabilir.");
	return *m_commandList;
}

void Device::setVSync(bool enabled) {
	m_vsync = enabled;
	if (m_backend)
		m_backend->setVSync(enabled);
}

void Device::resizeSwapchain(uint32_t width, uint32_t height) {
	m_swapchainWidth = width;
	m_swapchainHeight = height;
	if (m_backend && width > 0 && height > 0)
		m_backend->resizeSwapchain(width, height);
}

void Device::waitIdle() {
	if (m_backend)
		m_backend->waitIdle();
}

void Device::checkShaderHotReload() {
	CATALYST_PROFILE_FUNCTION();
	std::vector<ShaderHandle> reloaded;
	m_shaders.forEach([&](ShaderHandle handle, Shader& shader) {
		const auto writeTime = lastWriteTimeOrMin(shader.sourcePath);
		// Dosya o an erişilemiyorsa (kaydetme sırasında) bir sonraki kontrolde tekrar bakılır.
		if (writeTime == std::filesystem::file_time_type::min() || writeTime == shader.lastWriteTime)
			return;
		shader.lastWriteTime = writeTime;

		const std::string& name = displayName(shader.desc.debugName, shader.desc.path);
		CATALYST_CORE_INFO("Shader değişti, yeniden derleniyor: {0}", name);
		if (compileShader(shader)) {
			reloaded.push_back(handle);
			CATALYST_CORE_INFO("Shader yeniden yüklendi: {0}", name);
		}
		else {
			CATALYST_CORE_ERROR("Shader yeniden derlenemedi, önceki sürüm kullanılmaya devam ediyor: {0}", name);
		}
	});

	for (ShaderHandle shader : reloaded) {
		m_pipelines.forEach([&](PipelineHandle, GraphicsPipeline& pipeline) {
			if (pipeline.desc.shader == shader)
				createPipelineNative(pipeline);
		});
	}
}

// --- Ertelenmiş silme ---

void Device::deferDestroy(std::unique_ptr<NativeObject> object) {
	m_pendingDestroys.push_back({ m_frameNumber, std::move(object) });
}

void Device::processDeferredDestroys(bool all) {
	// GPU, bir kaynağı en fazla MaxFramesInFlight frame boyunca kullanıyor olabilir.
	std::erase_if(m_pendingDestroys, [&](const PendingDestroy& pending) {
		return all || m_frameNumber >= pending.frameNumber + MaxFramesInFlight;
	});
}

// --- Cihazın yeniden oluşturulması ---

void Device::releaseBackend() {
	if (!m_backend)
		return;
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(!m_inFrame, "releaseBackend frame içinde çağrılamaz.");

	m_backend->waitIdle();
	processDeferredDestroys(true);

	// Bağımlılık sırasıyla (kullananlar önce): resource set -> pipeline -> shader -> buffer.
	m_resourceSets.forEach([](ResourceSetHandle, ResourceSet& resourceSet) { resourceSet.native.reset(); });
	m_pipelines.forEach([](PipelineHandle, GraphicsPipeline& pipeline) { pipeline.native.reset(); });
	m_shaders.forEach([](ShaderHandle, Shader& shader) { shader.native.reset(); });
	m_buffers.forEach([](BufferHandle, Buffer& buffer) { buffer.native.reset(); });

	m_backend.reset();
	m_api = GraphicsAPI::None;
}

bool Device::attachBackend(GraphicsAPI api, Window& window) {
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(!m_backend, "attachBackend: önce releaseBackend çağrılmalı.");

	switch (api) {
	case GraphicsAPI::OpenGL: m_backend = createOpenGLBackend(*this, window); break;
	case GraphicsAPI::Vulkan:
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		CATALYST_CORE_ERROR("RHI: {0} henüz desteklenmiyor.", toString(api));
		break;
	}
	if (!m_backend)
		return false;

	m_api = api;
	m_backend->setVSync(m_vsync);
	if (m_swapchainWidth > 0 && m_swapchainHeight > 0)
		m_backend->resizeSwapchain(m_swapchainWidth, m_swapchainHeight);

	const DeviceInfo& info = m_backend->getInfo();
	CATALYST_CORE_INFO("RHI: {0} {1} | {2} | {3}", info.apiName, info.apiVersion, info.deviceName, info.vendor);

	recreateAllNatives();
	return true;
}

void Device::recreateAllNatives() {
	CATALYST_PROFILE_FUNCTION();
	size_t buffers = 0, shaders = 0, pipelines = 0, resourceSets = 0;

	// Bağımlılık sırasıyla (kullanılanlar önce): buffer -> shader -> pipeline -> resource set.
	m_buffers.forEach([&](BufferHandle, Buffer& buffer) {
		buffer.native = m_backend->createBuffer(buffer.desc, buffer.retainedData);
		++buffers;
	});
	m_shaders.forEach([&](ShaderHandle, Shader& shader) {
		compileShader(shader);
		++shaders;
	});
	m_pipelines.forEach([&](PipelineHandle, GraphicsPipeline& pipeline) {
		createPipelineNative(pipeline);
		++pipelines;
	});
	m_resourceSets.forEach([&](ResourceSetHandle, ResourceSet& resourceSet) {
		resourceSet.native = m_backend->createResourceSet(resourceSet.desc);
		++resourceSets;
	});

	if (buffers + shaders + pipelines + resourceSets > 0)
		CATALYST_CORE_INFO("RHI: kaynaklar yeniden oluşturuldu ({0} buffer, {1} shader, {2} pipeline, {3} resource set)",
			buffers, shaders, pipelines, resourceSets);
}
