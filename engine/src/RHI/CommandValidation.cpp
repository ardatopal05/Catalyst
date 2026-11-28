#include "RHI/CommandValidation.h"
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
		CATALYST_CORE_ERROR("{0}('{1}'): depth formatındaki texture'lar kopyalanamaz (henüz desteklenmiyor).", command, desc.debugName);
		return false;
	}
	out.region = region;
	if (!resolveTextureRegion(desc, mipLevel, out.region)) {
		CATALYST_CORE_ERROR("{0}('{1}'): mip {2} ya da bölge ({3},{4} {5}x{6}) geçersiz.", command, desc.debugName, mipLevel,
			region.x, region.y, region.width, region.height);
		return false;
	}
	const uint32_t texelSize = getFormatSize(desc.format);
	if (bufferOffset % 4 != 0 || bufferOffset % texelSize != 0) {
		CATALYST_CORE_ERROR("{0}('{1}'): buffer offset'i ({2}) 4'ün ve piksel boyutunun ({3}) katı olmalı.", command, desc.debugName, bufferOffset, texelSize);
		return false;
	}
	out.byteSize = static_cast<uint64_t>(out.region.width) * out.region.height * texelSize;
	if (bufferOffset + out.byteSize > out.buffer->desc.size) {
		CATALYST_CORE_ERROR("{0}('{1}'): buffer '{2}' küçük ({3}+{4} > {5}).", command, desc.debugName, out.buffer->desc.debugName,
			bufferOffset, out.byteSize, out.buffer->desc.size);
		return false;
	}
	return out.texture->native && out.buffer->native;
}
