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

		// draw*Indirect: stride (0 = sıkı paketli, sonra gerçek değeri yazılır) 4'ün katı ve en az bir argüman boyu;
		// bytes = drawCount argümanın kapladığı alan.
		bool drawIndirectLayout(const char* command, bool indexed, uint32_t drawCount, uint32_t& stride, uint64_t& bytes);
		// Argüman buffer'ı: Indirect kullanımlı, offset 4'ün katı, bytes kadar argüman sığıyor. Hata: nullptr.
		const Buffer* indirectArguments(const Device& device, const char* command, BufferHandle buffer, uint64_t offset, uint64_t bytes);
		// drawIndexedIndirect: argümanlardaki firstIndex index buffer'ın başından sayılır (OpenGL'de offset uygulanamaz).
		bool indirectIndexOffset(const char* command, uint64_t indexBufferOffset);
		// fillBuffer: offset ve boyut 4'ün katı, buffer'a sığıyor. Hata: nullptr.
		const Buffer* fillBuffer(const Device& device, BufferHandle buffer, uint64_t offset, uint64_t size);
	}
}
