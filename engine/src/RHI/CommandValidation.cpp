#include "RHI/CommandValidation.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"
#include "RHI/RHIResources.h"
#include "Core/Log/EngineLog.h"

using namespace Catalyst;
using namespace Catalyst::RHI;

bool Validation::bufferCopy(const Device& device, BufferHandle source, uint64_t sourceOffset, BufferHandle destination,
	uint64_t destinationOffset, uint64_t size, BufferCopy& out) {
	out.source = device.getBuffer(source);
	out.destination = device.getBuffer(destination);
	if (!out.source || !out.destination) {
		CATALYST_CORE_ERROR("copyBuffer: geçersiz BufferHandle.");
		return false;
	}
	if (size == 0 || sourceOffset + size > out.source->desc.size || destinationOffset + size > out.destination->desc.size) {
		CATALYST_CORE_ERROR("copyBuffer('{0}' -> '{1}'): aralık geçersiz ({2}+{3} / {4}, {5}+{3} / {6}).", out.source->desc.debugName,
			out.destination->desc.debugName, sourceOffset, size, out.source->desc.size, destinationOffset, out.destination->desc.size);
		return false;
	}
	if (source == destination && sourceOffset < destinationOffset + size && destinationOffset < sourceOffset + size) {
		CATALYST_CORE_ERROR("copyBuffer('{0}'): kaynak ve hedef aralıkları çakışıyor.", out.source->desc.debugName);
		return false;
	}
	return out.source->native && out.destination->native;
}

bool Validation::textureBufferCopy(const Device& device, const char* command, TextureHandle texture, uint32_t mipLevel,
	const TextureRegion& region, BufferHandle buffer, uint64_t bufferOffset, TextureBufferCopy& out) {
	out.texture = device.getTexture(texture);
	out.buffer = device.getBuffer(buffer);
	if (!out.texture || !out.buffer) {
		CATALYST_CORE_ERROR("{0}: geçersiz handle (texture ya da buffer).", command);
		return false;
	}
	const TextureDesc& desc = out.texture->desc;
	if (isDepthFormat(desc.format)) {
		CATALYST_CORE_ERROR("{0}('{1}'): depth formatındaki texture'lar kopyalanamaz.", command, desc.debugName);
		return false;
	}
	out.region = region;
	if (!resolveTextureRegion(desc, mipLevel, out.region)) {
		CATALYST_CORE_ERROR("{0}('{1}'): mip {2} ya da bölge ({3},{4},{5} {6}x{7}x{8}) geçersiz.", command, desc.debugName, mipLevel,
			region.x, region.y, region.z, region.width, region.height, region.depth);
		return false;
	}
	const uint32_t texelSize = getFormatSize(desc.format);
	if (bufferOffset % 4 != 0 || bufferOffset % texelSize != 0) {
		CATALYST_CORE_ERROR("{0}('{1}'): buffer offset'i ({2}) 4'ün ve piksel boyutunun ({3}) katı olmalı.", command, desc.debugName, bufferOffset, texelSize);
		return false;
	}
	// Dizilerde katmanlar, 3D texture'da derinlik dilimleri art arda (sıkı paketli).
	out.byteSize = static_cast<uint64_t>(out.region.width) * out.region.height * out.region.depth * texelSize;
	if (bufferOffset + out.byteSize > out.buffer->desc.size) {
		CATALYST_CORE_ERROR("{0}('{1}'): buffer '{2}' küçük ({3}+{4} > {5}).", command, desc.debugName, out.buffer->desc.debugName,
			bufferOffset, out.byteSize, out.buffer->desc.size);
		return false;
	}
	return out.texture->native && out.buffer->native;
}

bool Validation::drawIndirectLayout(const char* command, bool indexed, uint32_t drawCount, uint32_t& stride, uint64_t& bytes) {
	const uint32_t argumentSize = indexed ? sizeof(DrawIndexedIndirectArguments) : sizeof(DrawIndirectArguments);
	if (stride == 0)
		stride = argumentSize;
	if (stride % 4 != 0 || stride < argumentSize) {
		CATALYST_CORE_ERROR("{0}: stride ({1}) 4'ün katı ve en az {2} olmalı.", command, stride, argumentSize);
		return false;
	}
	bytes = static_cast<uint64_t>(drawCount - 1) * stride + argumentSize;
	return true;
}

const Buffer* Validation::indirectArguments(const Device& device, const char* command, BufferHandle handle, uint64_t offset, uint64_t bytes) {
	const Buffer* buffer = device.getBuffer(handle);
	if (!buffer || !buffer->native) {
		CATALYST_CORE_ERROR("{0}: geçersiz argüman buffer'ı.", command);
		return nullptr;
	}
	if (!hasFlag(buffer->desc.usage, BufferUsage::Indirect)) {
		CATALYST_CORE_ERROR("{0}: '{1}' Indirect kullanımıyla oluşturulmamış.", command, buffer->desc.debugName);
		return nullptr;
	}
	if (offset % 4 != 0 || offset + bytes > buffer->desc.size) {
		CATALYST_CORE_ERROR("{0}: '{1}' içinde offset {2} + {3} bayt geçersiz (offset 4'ün katı olmalı, buffer {4} bayt).", command,
			buffer->desc.debugName, offset, bytes, buffer->desc.size);
		return nullptr;
	}
	return buffer;
}

bool Validation::indirectIndexOffset(const char* command, uint64_t indexBufferOffset) {
	if (indexBufferOffset == 0)
		return true;
	CATALYST_CORE_ERROR("{0}: index buffer offset'i 0 olmalı (argümanlardaki firstIndex kullanılır).", command);
	return false;
}

const Buffer* Validation::fillBuffer(const Device& device, BufferHandle handle, uint64_t offset, uint64_t size) {
	const Buffer* buffer = device.getBuffer(handle);
	if (!buffer || !buffer->native) {
		CATALYST_CORE_ERROR("fillBuffer: geçersiz BufferHandle.");
		return nullptr;
	}
	if (offset % 4 != 0 || size % 4 != 0 || offset >= buffer->desc.size || offset + size > buffer->desc.size) {
		CATALYST_CORE_ERROR("fillBuffer('{0}'): offset {1} ve boyut {2} 4'ün katı olmalı ve buffer'a ({3} bayt) sığmalı.", buffer->desc.debugName,
			offset, size, buffer->desc.size);
		return nullptr;
	}
	return buffer;
}
