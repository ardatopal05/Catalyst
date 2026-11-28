#pragma once
// RHI'nin iç detayı: backend komut listelerinin ortak doğrulamaları. Hata varsa log'larlar ve false dönerler;
// böylece her backend aynı kuralları uygular (bir backend'de çalışıp diğerinde çöken kod olmasın).
#include "RHI/RHITypes.h"

#include <cstdint>

namespace Catalyst::RHI {
	class Device;
	struct Buffer;
	struct Texture;

	namespace Validation {
		struct BufferCopy {
			const Buffer* source = nullptr;
			const Buffer* destination = nullptr;
		};
		bool bufferCopy(const Device& device, BufferHandle source, uint64_t sourceOffset, BufferHandle destination, uint64_t destinationOffset,
			uint64_t size, BufferCopy& out);

		// texture <-> buffer. region çözülmüş halde döner; byteSize = bölgenin sıkı paketlenmiş boyutu.
		struct TextureBufferCopy {
			const Texture* texture = nullptr;
			const Buffer* buffer = nullptr;
			TextureRegion region;
			uint64_t byteSize = 0;
		};
		bool textureBufferCopy(const Device& device, const char* command, TextureHandle texture, uint32_t mipLevel, const TextureRegion& region,
			BufferHandle buffer, uint64_t bufferOffset, TextureBufferCopy& out);
	}
}
