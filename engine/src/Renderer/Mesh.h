#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

namespace Catalyst {
	namespace RHI { class Device; }

	// GPU'daki bir mesh: vertex + index buffer handle'ları. Geçici bir yapı: Faz 3'te glTF mesh'leri ve
	// submesh'ler, Faz 6'da mesh asset'leri (built-in primitive'ler sabit UUID'li asset'ler olarak) gelecek.
	// Buffer'lar RecreatePolicy::RetainInitialData ile oluşturulur: cihaz yeniden kurulunca kendiliğinden geri gelir.
	struct CATALYST_API Mesh {
		RHI::BufferHandle vertexBuffer;
		RHI::BufferHandle indexBuffer;
		uint32_t indexCount = 0;
		RHI::IndexType indexType = RHI::IndexType::U32;

		// Built-in primitive'lerin vertex düzeni: yalnızca pozisyon.
		static const RHI::VertexLayout& getPositionLayout();

		// XY düzleminde, merkezi orijinde, 1x1 birimlik (saat yönünün tersine sarılmış).
		static Mesh createTriangle(RHI::Device& device);
		static Mesh createQuad(RHI::Device& device);

		void destroy(RHI::Device& device);
	};
}
