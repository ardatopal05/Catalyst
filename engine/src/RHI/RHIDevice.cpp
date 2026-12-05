#include "RHI/RHIDevice.h"
#include "RHI/CommandList.h"
#include "RHI/RHIBackend.h"
#include "RHI/RHIResources.h"
#include "Core/Assert.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#include <algorithm>
#include <cwctype>
#include <cstring>
#include <format>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {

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
	case GraphicsAPI::Vulkan: applyVulkanWindowHints(); break;
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		break;
	}
}

bool Device::isSupported(GraphicsAPI api) {
	switch (api) {
	case GraphicsAPI::OpenGL: return true;
	case GraphicsAPI::Vulkan: return isVulkanAvailable();
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		break;
	}
	return false;
}

// --- Yaşam döngüsü ---

Device::Device(GraphicsAPI api, Window& window) {
	CATALYST_PROFILE_FUNCTION();
	const std::filesystem::path cacheDirectory = FileSystem::resolve("project://Library/ShaderCache");
	m_shaderCompiler.setCacheDirectory(cacheDirectory);
	// Motorun ortak shader dosyaları (#include "Common.hlsli") projelerin shader'larından da bulunsun.
	m_shaderCompiler.addIncludeDirectory(FileSystem::resolve("engine://shaders"));
	attachBackend(api, window);
}

Device::~Device() {
	releaseBackend();
	m_resourceSets.clear();
	m_computePipelines.clear();
	m_pipelines.clear();
	m_shaders.clear();
	m_samplers.clear();
	m_textures.clear();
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

const std::vector<GpuTiming>& Device::getGpuTimings() const {
	static const std::vector<GpuTiming> empty;
	return m_backend ? m_backend->getGpuTimings() : empty;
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

bool Device::readBuffer(BufferHandle handle, std::span<std::byte> destination, uint64_t offset) {
	const Buffer* buffer = m_buffers.resolve(handle);
	if (!buffer) {
		CATALYST_CORE_WARN("readBuffer: geçersiz BufferHandle.");
		return false;
	}
	if (buffer->desc.memory != MemoryType::Readback) {
		CATALYST_CORE_ERROR("readBuffer('{0}'): yalnızca MemoryType::Readback buffer'lar okunabilir.", buffer->desc.debugName);
		return false;
	}
	if (offset + destination.size() > buffer->desc.size) {
		CATALYST_CORE_ERROR("readBuffer('{0}'): okuma ({1}+{2}) buffer boyutunu ({3}) aşıyor.", buffer->desc.debugName, offset, destination.size(), buffer->desc.size);
		return false;
	}
	if (!buffer->native)
		return false;
	m_backend->readBuffer(*buffer->native, offset, destination);
	return true;
}

void Device::destroyBuffer(BufferHandle handle) {
	std::unique_ptr<Buffer> buffer = m_buffers.take(handle);
	if (buffer && buffer->native)
		deferDestroy(std::move(buffer->native));
}

// --- Texture ---

TextureHandle Device::createTexture(const TextureDesc& inputDesc, std::span<const std::byte> mip0Data) {
	const std::string& name = inputDesc.debugName;
	if (isSwapchainPlaceholder(inputDesc.format)) {
		CATALYST_CORE_ERROR("createTexture('{0}'): Format::SwapchainColor/SwapchainDepth yalnızca pipeline desc'lerinde kullanılır.", name);
		return {};
	}
	if (inputDesc.width == 0 || inputDesc.height == 0 || inputDesc.format == Format::Unknown || inputDesc.usage == TextureUsage::None) {
		CATALYST_CORE_ERROR("createTexture('{0}'): boyut, format ve kullanım (usage) belirtilmeli ({1}x{2}).", name, inputDesc.width, inputDesc.height);
		return {};
	}
	if (isDepthFormat(inputDesc.format) && hasFlag(inputDesc.usage, TextureUsage::ColorAttachment)) {
		CATALYST_CORE_ERROR("createTexture('{0}'): depth formatındaki texture color attachment olamaz.", name);
		return {};
	}
	if (hasFlag(inputDesc.usage, TextureUsage::DepthStencilAttachment) && !isDepthFormat(inputDesc.format)) {
		CATALYST_CORE_ERROR("createTexture('{0}'): depth attachment için depth formatı gerekli.", name);
		return {};
	}
	if (hasFlag(inputDesc.usage, TextureUsage::Storage) && (isDepthFormat(inputDesc.format) || isSRGBFormat(inputDesc.format))) {
		CATALYST_CORE_ERROR("createTexture('{0}'): depth ve sRGB formatlı texture'lar Storage olamaz.", name);
		return {};
	}

	TextureDesc desc = inputDesc;
	switch (desc.dimension) {
	case TextureDimension::Texture2D:
		desc.arrayLayers = 1;
		desc.depth = 1;
		break;
	case TextureDimension::Texture2DArray:
		desc.depth = 1;
		if (desc.arrayLayers == 0) {
			CATALYST_CORE_ERROR("createTexture('{0}'): dizi en az bir katmanlı olmalı.", name);
			return {};
		}
		break;
	case TextureDimension::TextureCube:
	case TextureDimension::TextureCubeArray:
		desc.depth = 1;
		if (desc.dimension == TextureDimension::TextureCube)
			desc.arrayLayers = 6;
		if (desc.width != desc.height || desc.arrayLayers == 0 || desc.arrayLayers % 6 != 0) {
			CATALYST_CORE_ERROR("createTexture('{0}'): küp texture kare olmalı ve katman sayısı 6'nın katı olmalı ({1}x{2}, {3} katman).", name,
				desc.width, desc.height, desc.arrayLayers);
			return {};
		}
		break;
	case TextureDimension::Texture3D:
		desc.arrayLayers = 1;
		if (desc.depth == 0 || isDepthFormat(desc.format) || hasFlag(desc.usage, TextureUsage::DepthStencilAttachment)) {
			CATALYST_CORE_ERROR("createTexture('{0}'): 3D texture'ın derinliği 0 olamaz ve depth formatı olamaz.", name);
			return {};
		}
		break;
	}
	const uint32_t fullChain = calculateMipLevels(desc.width, desc.height, desc.dimension == TextureDimension::Texture3D ? desc.depth : 1);
	if (desc.mipLevels == 0) {
		desc.mipLevels = fullChain;
	}
	else if (desc.mipLevels > fullChain) {
		CATALYST_CORE_WARN("createTexture('{0}'): {1} mip seviyesi istendi, en fazla {2} olabilir.", name, desc.mipLevels, fullChain);
		desc.mipLevels = fullChain;
	}

	// Başlangıç verisi: mip 0'ın bütün katmanları (ya da 3D'de dilimleri) art arda.
	const uint64_t expectedSize = static_cast<uint64_t>(desc.width) * desc.height * desc.depth * desc.arrayLayers * getFormatSize(desc.format);
	if (!mip0Data.empty() && mip0Data.size() != expectedSize) {
		CATALYST_CORE_ERROR("createTexture('{0}'): veri {1} bayt, {2}x{3}x{4} ({5} katman) için {6} bayt olmalı.", name, mip0Data.size(), desc.width,
			desc.height, desc.depth, desc.arrayLayers, expectedSize);
		return {};
	}

	auto texture = std::make_unique<Texture>();
	texture->desc = desc;
	if (desc.recreatePolicy == RecreatePolicy::RetainInitialData && !mip0Data.empty())
		texture->retainedData.assign(mip0Data.begin(), mip0Data.end());
	if (m_backend)
		texture->native = m_backend->createTexture(desc, mip0Data);
	return m_textures.add(std::move(texture));
}

void Device::updateTexture(TextureHandle handle, std::span<const std::byte> data, const TextureRegion& inputRegion, uint32_t mipLevel) {
	Texture* texture = m_textures.resolve(handle);
	if (!texture) {
		CATALYST_CORE_WARN("updateTexture: geçersiz TextureHandle.");
		return;
	}
	const TextureDesc& desc = texture->desc;
	if (mipLevel >= desc.mipLevels) {
		CATALYST_CORE_ERROR("updateTexture('{0}'): mip {1} yok ({2} seviye).", desc.debugName, mipLevel, desc.mipLevels);
		return;
	}
	TextureRegion region = inputRegion;
	if (!resolveTextureRegion(desc, mipLevel, region)) {
		CATALYST_CORE_ERROR("updateTexture('{0}'): bölge ({1},{2},{3} {4}x{5}x{6}) mip {7} boyutunu aşıyor.", desc.debugName,
			region.x, region.y, region.z, region.width, region.height, region.depth, mipLevel);
		return;
	}
	const size_t pixelSize = getFormatSize(desc.format);
	const size_t rowSize = static_cast<size_t>(region.width) * pixelSize;
	const size_t sliceSize = rowSize * region.height;
	if (data.size() != sliceSize * region.depth) {
		CATALYST_CORE_ERROR("updateTexture('{0}'): veri {1} bayt, bölge için {2} bayt olmalı.", desc.debugName, data.size(), sliceSize * region.depth);
		return;
	}

	// Tutulan kopya (mip 0) güncel kalmalı: cihaz yeniden kurulunca son hali yüklensin.
	if (mipLevel == 0 && desc.recreatePolicy == RecreatePolicy::RetainInitialData) {
		const size_t fullRow = static_cast<size_t>(desc.width) * pixelSize;
		const size_t fullSlice = fullRow * desc.height;
		texture->retainedData.resize(fullSlice * desc.depth * desc.arrayLayers);
		for (uint32_t slice = 0; slice < region.depth; ++slice)
			for (uint32_t row = 0; row < region.height; ++row)
				std::memcpy(texture->retainedData.data() + (region.z + slice) * fullSlice + (region.y + row) * fullRow + region.x * pixelSize,
					data.data() + slice * sliceSize + row * rowSize, rowSize);
	}
	if (texture->native)
		m_backend->updateTexture(*texture->native, desc, mipLevel, region, data);
}

void Device::destroyTexture(TextureHandle handle) {
	std::unique_ptr<Texture> texture = m_textures.take(handle);
	if (texture && texture->native)
		deferDestroy(std::move(texture->native));
}

const TextureDesc* Device::getTextureDesc(TextureHandle handle) const {
	const Texture* texture = m_textures.resolve(handle);
	return texture ? &texture->desc : nullptr;
}

// --- Sampler ---

SamplerHandle Device::createSampler(const SamplerDesc& desc) {
	auto sampler = std::make_unique<Sampler>();
	sampler->desc = desc;
	if (m_backend)
		sampler->native = m_backend->createSampler(desc);
	return m_samplers.add(std::move(sampler));
}

void Device::destroySampler(SamplerHandle handle) {
	std::unique_ptr<Sampler> sampler = m_samplers.take(handle);
	if (sampler && sampler->native)
		deferDestroy(std::move(sampler->native));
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

const ShaderDesc* Device::getShaderDesc(ShaderHandle handle) const {
	const Shader* shader = m_shaders.resolve(handle);
	return shader ? &shader->desc : nullptr;
}

bool Device::compileShader(Shader& shader) {
	CATALYST_PROFILE_FUNCTION();
	const std::string& name = displayName(shader.desc.debugName, shader.desc.path);

	ShaderCompileResult result = m_shaderCompiler.compile(shader.sourcePath, shader.desc, m_backend->getShaderTarget());
	// Bağımlılıklar başarısız derlemede de güncellenir: hata bir include'daysa o dosya kaydedilince yeniden denensin.
	if (!result.dependencies.empty() || result.success) {
		shader.dependencies = std::move(result.dependencies);
		shader.dependencyWriteTimes.clear();
		for (const std::filesystem::path& dependency : shader.dependencies)
			shader.dependencyWriteTimes.push_back(lastWriteTimeOrMin(dependency));
	}
	if (!result.success) {
		CATALYST_CORE_ERROR("Shader derlenemedi ({0}):\n{1}", name, result.errors);
		shader.lastError = std::move(result.errors);
		return false;
	}

	std::unique_ptr<NativeShader> native = m_backend->createShader(shader.desc, result.shader);
	if (!native) {
		shader.lastError = std::format("{} backend'i shader'ı kabul etmedi (ayrıntılar log'da).", toString(m_api));
		return false;
	}
	shader.lastError.clear();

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

	// Swapchain yer tutucuları o anki backend'in formatlarına çevrilir. Desc'te yer tutucu kalır: API değişince
	// pipeline yeni swapchain formatıyla kurulur.
	if (std::ranges::find(pipeline.desc.colorFormats, Format::SwapchainDepth) != pipeline.desc.colorFormats.end()
		|| pipeline.desc.depthFormat == Format::SwapchainColor) {
		CATALYST_CORE_ERROR("Pipeline '{0}': SwapchainDepth color formatı, SwapchainColor depth formatı olamaz.", name);
		return;
	}
	GraphicsPipelineDesc resolved = pipeline.desc;
	for (Format& format : resolved.colorFormats)
		if (format == Format::SwapchainColor)
			format = m_backend->getSwapchainFormat();
	if (resolved.depthFormat == Format::SwapchainDepth)
		resolved.depthFormat = m_backend->getSwapchainDepthFormat();

	std::unique_ptr<NativePipeline> native = m_backend->createGraphicsPipeline(resolved, *shader->native);
	if (!native)
		return;	// eski native (varsa) çalışmaya devam eder

	if (pipeline.native)
		deferDestroy(std::move(pipeline.native));
	pipeline.native = std::move(native);
	pipeline.pushConstantSize = shader->reflection.pushConstantSize;
}

ComputePipelineHandle Device::createComputePipeline(const ComputePipelineDesc& desc) {
	auto pipeline = std::make_unique<ComputePipeline>();
	pipeline->desc = desc;
	if (m_backend)
		createPipelineNative(*pipeline);
	return m_computePipelines.add(std::move(pipeline));
}

void Device::destroyPipeline(ComputePipelineHandle handle) {
	std::unique_ptr<ComputePipeline> pipeline = m_computePipelines.take(handle);
	if (pipeline && pipeline->native)
		deferDestroy(std::move(pipeline->native));
}

void Device::createPipelineNative(ComputePipeline& pipeline) {
	const std::string& name = displayName(pipeline.desc.debugName, "compute pipeline");
	const Shader* shader = m_shaders.resolve(pipeline.desc.shader);
	if (!shader) {
		CATALYST_CORE_ERROR("Compute pipeline '{0}': geçersiz ShaderHandle.", name);
		return;
	}
	if (!shader->desc.isCompute()) {
		CATALYST_CORE_ERROR("Compute pipeline '{0}': shader compute değil (ShaderDesc::computeEntry boş).", name);
		return;
	}
	if (!shader->native)
		return;	// shader derlenemedi; düzeltilince hot reload pipeline'ı yeniden kurar
	std::unique_ptr<NativeComputePipeline> native = m_backend->createComputePipeline(pipeline.desc, *shader->native);
	if (!native)
		return;
	if (pipeline.native)
		deferDestroy(std::move(pipeline.native));
	pipeline.native = std::move(native);
	pipeline.pushConstantSize = shader->reflection.pushConstantSize;
}

// --- Resource set ---

ResourceSetHandle Device::createResourceSet(const ResourceSetDesc& desc) {
	for (const BufferBinding& binding : desc.buffers) {
		const Buffer* buffer = m_buffers.resolve(binding.buffer);
		if (!buffer)
			CATALYST_CORE_ERROR("ResourceSet '{0}': b{1} geçersiz bir buffer'a işaret ediyor.", desc.debugName, binding.binding);
		else if (!hasFlag(buffer->desc.usage, BufferUsage::Uniform))
			CATALYST_CORE_ERROR("ResourceSet '{0}': b{1} ('{2}') Uniform kullanımıyla oluşturulmamış.", desc.debugName, binding.binding, buffer->desc.debugName);
		if (binding.binding >= MaxUniformBuffersPerSet)
			CATALYST_CORE_ERROR("ResourceSet '{0}': b{1} sınırın dışında (en fazla b{2}).", desc.debugName, binding.binding, MaxUniformBuffersPerSet - 1);
	}
	for (const TextureBinding& binding : desc.textures) {
		const Texture* texture = m_textures.resolve(binding.texture);
		if (!texture)
			CATALYST_CORE_ERROR("ResourceSet '{0}': t{1} geçersiz bir texture'a işaret ediyor.", desc.debugName, binding.binding);
		else if (!hasFlag(texture->desc.usage, TextureUsage::Sampled))
			CATALYST_CORE_ERROR("ResourceSet '{0}': t{1} ('{2}') Sampled kullanımıyla oluşturulmamış.", desc.debugName, binding.binding, texture->desc.debugName);
		if (binding.binding >= MaxTexturesPerSet)
			CATALYST_CORE_ERROR("ResourceSet '{0}': t{1} sınırın dışında (en fazla t{2}).", desc.debugName, binding.binding, MaxTexturesPerSet - 1);
	}
	for (const SamplerBinding& binding : desc.samplers) {
		if (!m_samplers.isValid(binding.sampler))
			CATALYST_CORE_ERROR("ResourceSet '{0}': s{1} geçersiz bir sampler'a işaret ediyor.", desc.debugName, binding.binding);
		if (binding.binding >= MaxSamplersPerSet)
			CATALYST_CORE_ERROR("ResourceSet '{0}': s{1} sınırın dışında (en fazla s{2}).", desc.debugName, binding.binding, MaxSamplersPerSet - 1);
	}
	const auto checkStorageBuffer = [&](const BufferBinding& binding, char registerType, uint32_t limit) {
		const Buffer* buffer = m_buffers.resolve(binding.buffer);
		if (!buffer)
			CATALYST_CORE_ERROR("ResourceSet '{0}': {1}{2} geçersiz bir buffer'a işaret ediyor.", desc.debugName, registerType, binding.binding);
		else if (!hasFlag(buffer->desc.usage, BufferUsage::Storage))
			CATALYST_CORE_ERROR("ResourceSet '{0}': {1}{2} ('{3}') Storage kullanımıyla oluşturulmamış.", desc.debugName, registerType, binding.binding,
				buffer->desc.debugName);
		if (binding.binding >= limit)
			CATALYST_CORE_ERROR("ResourceSet '{0}': {1}{2} sınırın dışında (en fazla {1}{3}).", desc.debugName, registerType, binding.binding, limit - 1);
	};
	for (const BufferBinding& binding : desc.structuredBuffers)
		checkStorageBuffer(binding, 't', MaxStructuredBuffersPerSet);
	for (const BufferBinding& binding : desc.storageBuffers)
		checkStorageBuffer(binding, 'u', MaxStorageResourcesPerSet);
	for (const StorageTextureBinding& binding : desc.storageTextures) {
		const Texture* texture = m_textures.resolve(binding.texture);
		if (!texture)
			CATALYST_CORE_ERROR("ResourceSet '{0}': u{1} geçersiz bir texture'a işaret ediyor.", desc.debugName, binding.binding);
		else if (!hasFlag(texture->desc.usage, TextureUsage::Storage))
			CATALYST_CORE_ERROR("ResourceSet '{0}': u{1} ('{2}') Storage kullanımıyla oluşturulmamış.", desc.debugName, binding.binding, texture->desc.debugName);
		else if (binding.mipLevel >= texture->desc.mipLevels)
			CATALYST_CORE_ERROR("ResourceSet '{0}': u{1} ('{2}') mip {3} yok.", desc.debugName, binding.binding, texture->desc.debugName, binding.mipLevel);
		if (binding.binding >= MaxStorageResourcesPerSet)
			CATALYST_CORE_ERROR("ResourceSet '{0}': u{1} sınırın dışında (en fazla u{2}).", desc.debugName, binding.binding, MaxStorageResourcesPerSet - 1);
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
	// Backend bu yuvanın önceki frame'inin (MaxFramesInFlight frame öncesi) GPU'da bitmesini bekler. Ertelenmiş
	// silmeler ancak ondan sonra yapılabilir: Vulkan/D3D12'de GPU'nun hâlâ okuduğu nesne silinemez.
	m_inFrame = true;
	m_commandList = &m_backend->beginFrame(getFrameIndex());
	m_commandList->resetStats();
	processDeferredDestroys(false);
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

std::vector<ShaderHandle> Device::onFilesChanged(std::span<const FileChange> changes) {
	CATALYST_PROFILE_FUNCTION();
	const auto key = [](const std::filesystem::path& path) {
		std::wstring text = path.lexically_normal().native();
		for (wchar_t& c : text)
			c = static_cast<wchar_t>(std::towlower(c));
		return text;
	};
	std::vector<std::wstring> changed;
	for (const FileChange& change : changes) {
		if (change.action == FileChange::Action::Modified || change.action == FileChange::Action::Added || change.action == FileChange::Action::Renamed)
			changed.push_back(key(change.path));
	}
	std::vector<ShaderHandle> reloaded;
	if (changed.empty())
		return reloaded;
	m_shaders.forEach([&](ShaderHandle handle, Shader& shader) {
		if (!shaderUsesAny(shader, changed))
			return;
		// Aynı içerik için ikinci olay (editörler dosyayı birkaç adımda yazar) yeniden derletmesin: kaynak ya da
		// include'lardan birinin zamanı gerçekten değişmiş olmalı.
		bool modified = false;
		const auto writeTime = lastWriteTimeOrMin(shader.sourcePath);
		if (writeTime != std::filesystem::file_time_type::min() && writeTime != shader.lastWriteTime) {
			shader.lastWriteTime = writeTime;
			modified = true;
		}
		for (size_t i = 0; i < shader.dependencies.size(); ++i) {
			const auto dependencyTime = lastWriteTimeOrMin(shader.dependencies[i]);
			if (dependencyTime != std::filesystem::file_time_type::min() && dependencyTime != shader.dependencyWriteTimes[i]) {
				shader.dependencyWriteTimes[i] = dependencyTime;
				modified = true;
			}
		}
		if (!modified)
			return;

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
	for (ShaderHandle shader : reloaded)
		rebuildPipelinesUsing(shader);
	return reloaded;
}

bool Device::shaderUsesAny(const Shader& shader, const std::vector<std::wstring>& changedKeys) const {
	const auto key = [](const std::filesystem::path& path) {
		std::wstring text = path.lexically_normal().native();
		for (wchar_t& c : text)
			c = static_cast<wchar_t>(std::towlower(c));
		return text;
	};
	if (std::find(changedKeys.begin(), changedKeys.end(), key(shader.sourcePath)) != changedKeys.end())
		return true;
	for (const std::filesystem::path& dependency : shader.dependencies)
		if (std::find(changedKeys.begin(), changedKeys.end(), key(dependency)) != changedKeys.end())
			return true;
	return false;
}

void Device::rebuildPipelinesUsing(ShaderHandle shader) {
	m_pipelines.forEach([&](PipelineHandle, GraphicsPipeline& pipeline) {
		if (pipeline.desc.shader == shader)
			createPipelineNative(pipeline);
	});
	m_computePipelines.forEach([&](ComputePipelineHandle, ComputePipeline& pipeline) {
		if (pipeline.desc.shader == shader)
			createPipelineNative(pipeline);
	});
}

bool Device::reloadShader(ShaderHandle handle) {
	Shader* shader = m_shaders.resolve(handle);
	if (!shader || !m_backend)
		return false;
	shader->lastWriteTime = lastWriteTimeOrMin(shader->sourcePath);
	const std::string& name = displayName(shader->desc.debugName, shader->desc.path);
	if (!compileShader(*shader)) {
		CATALYST_CORE_ERROR("Shader yeniden derlenemedi, önceki sürüm kullanılmaya devam ediyor: {0}", name);
		return false;
	}
	rebuildPipelinesUsing(handle);
	CATALYST_CORE_INFO("Shader yeniden yüklendi: {0}", name);
	return true;
}

std::vector<ShaderStatus> Device::getShaderStatuses() const {
	std::vector<ShaderStatus> statuses;
	statuses.reserve(m_shaders.size());
	m_shaders.forEach([&](ShaderHandle handle, const Shader& shader) {
		statuses.push_back({ handle, displayName(shader.desc.debugName, shader.desc.path), shader.desc.path, shader.native != nullptr, shader.lastError });
	});
	return statuses;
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

	// Bağımlılık sırasıyla (kullananlar önce): resource set -> pipeline -> shader -> sampler/texture/buffer.
	m_resourceSets.forEach([](ResourceSetHandle, ResourceSet& resourceSet) { resourceSet.native.reset(); });
	m_pipelines.forEach([](PipelineHandle, GraphicsPipeline& pipeline) { pipeline.native.reset(); });
	m_computePipelines.forEach([](ComputePipelineHandle, ComputePipeline& pipeline) { pipeline.native.reset(); });
	m_shaders.forEach([](ShaderHandle, Shader& shader) { shader.native.reset(); });
	m_samplers.forEach([](SamplerHandle, Sampler& sampler) { sampler.native.reset(); });
	m_textures.forEach([](TextureHandle, Texture& texture) { texture.native.reset(); });
	m_buffers.forEach([](BufferHandle, Buffer& buffer) { buffer.native.reset(); });

	m_backend.reset();
	m_api = GraphicsAPI::None;
}

bool Device::attachBackend(GraphicsAPI api, Window& window) {
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(!m_backend, "attachBackend: önce releaseBackend çağrılmalı.");

	switch (api) {
	case GraphicsAPI::OpenGL: m_backend = createOpenGLBackend(*this, window); break;
	case GraphicsAPI::Vulkan: m_backend = createVulkanBackend(*this, window); break;
	case GraphicsAPI::Direct3D12:
	case GraphicsAPI::None:
		CATALYST_CORE_ERROR("RHI: {0} desteklenmiyor.", toString(api));
		break;
	}
	if (!m_backend)
		return false;

	m_api = api;
	++m_backendGeneration;
	m_backend->setVSync(m_vsync);
	if (m_swapchainWidth > 0 && m_swapchainHeight > 0)
		m_backend->resizeSwapchain(m_swapchainWidth, m_swapchainHeight);

	const DeviceInfo& info = m_backend->getInfo();
	CATALYST_CORE_INFO("RHI: {0} {1} | {2} | {3}", info.apiName, info.apiVersion, info.deviceName, info.vendor);

	// Kaynakların yeniden kurulması (shader derleme, texture yükleme) zaman alabilir; pencere o sırada boş kalmasın.
	if (m_buffers.size() + m_textures.size() + m_shaders.size() > 0)
		presentLoadingFrame();
	recreateAllNatives();
	return true;
}

void Device::presentLoadingFrame() {
	if (m_swapchainWidth == 0 || m_swapchainHeight == 0)
		return;
	CATALYST_PROFILE_FUNCTION();
	CommandList& commandList = beginFrame();
	RenderingInfo rendering;
	rendering.colorAttachments = { { .loadOp = LoadOp::Clear, .clearColor = { 0.1f, 0.1f, 0.1f, 1.0f } } };
	commandList.beginRendering(rendering);
	commandList.endRendering();
	endFrame();
}

void Device::recreateAllNatives() {
	CATALYST_PROFILE_FUNCTION();
	size_t buffers = 0, textures = 0, samplers = 0, shaders = 0, pipelines = 0, resourceSets = 0;

	// Bağımlılık sırasıyla (kullanılanlar önce): buffer/texture/sampler -> shader -> pipeline -> resource set.
	m_buffers.forEach([&](BufferHandle, Buffer& buffer) {
		buffer.native = m_backend->createBuffer(buffer.desc, buffer.retainedData);
		++buffers;
	});
	m_textures.forEach([&](TextureHandle, Texture& texture) {
		texture.native = m_backend->createTexture(texture.desc, texture.retainedData);
		++textures;
	});
	m_samplers.forEach([&](SamplerHandle, Sampler& sampler) {
		sampler.native = m_backend->createSampler(sampler.desc);
		++samplers;
	});
	m_shaders.forEach([&](ShaderHandle, Shader& shader) {
		compileShader(shader);
		++shaders;
	});
	m_pipelines.forEach([&](PipelineHandle, GraphicsPipeline& pipeline) {
		createPipelineNative(pipeline);
		++pipelines;
	});
	m_computePipelines.forEach([&](ComputePipelineHandle, ComputePipeline& pipeline) {
		createPipelineNative(pipeline);
		++pipelines;
	});
	m_resourceSets.forEach([&](ResourceSetHandle, ResourceSet& resourceSet) {
		resourceSet.native = m_backend->createResourceSet(resourceSet.desc);
		++resourceSets;
	});

	if (buffers + textures + samplers + shaders + pipelines + resourceSets > 0)
		CATALYST_CORE_INFO("RHI: kaynaklar yeniden oluşturuldu ({0} buffer, {1} texture, {2} sampler, {3} shader, {4} pipeline, {5} resource set)",
			buffers, textures, samplers, shaders, pipelines, resourceSets);
}
