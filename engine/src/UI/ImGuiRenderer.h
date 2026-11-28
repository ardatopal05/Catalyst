#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

struct ImDrawData;
struct ImTextureData;

namespace Catalyst::RHI {
	class CommandList;
	class Device;
}

namespace Catalyst::UI {
	// Dear ImGui'nin RHI üzerindeki renderer'ı (roadmap Faz 4'teki işin öne çekilmiş hali). Resmi GL backend'inin
	// aksine RHI'nin arkasından GL durumu değiştirmez, her backend'de aynı kodla çalışır ve kaynakları RHI handle'ı
	// olduğu için cihaz yeniden oluşturulduğunda kendiliğinden geri gelir.
	//
	// Yazı tipi atlası dinamiktir (ImGuiBackendFlags_RendererHasTextures): ImGui yeni glif/boyut istedikçe texture
	// oluşturma/güncelleme isteklerini bu sınıf karşılar.
	class ImGuiRenderer {
	public:
		explicit ImGuiRenderer(RHI::Device& device);
		~ImGuiRenderer();
		ImGuiRenderer(const ImGuiRenderer&) = delete;
		ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

		// Texture isteklerini işler, vertex/index verisini yükler ve swapchain'e çizer. Bu frame swapchain'e daha önce
		// bir şey çizildiyse üstüne çizer, çizilmediyse önce temizler.
		void render(RHI::CommandList& commandList, ImDrawData* drawData);
	private:
		struct FrameBuffers {
			RHI::BufferHandle vertices;
			RHI::BufferHandle indices;
			uint64_t vertexCapacity = 0;
			uint64_t indexCapacity = 0;
		};
		struct CachedResourceSet {
			RHI::ResourceSetHandle set;
			uint64_t lastUsedFrame = 0;
		};

		void updateTexture(ImTextureData& texture);
		void destroyTexture(ImTextureData& texture);
		void ensureCapacity(RHI::BufferHandle& buffer, uint64_t& capacity, uint64_t required, RHI::BufferUsage usage, const char* name);
		// ImTextureID (RHI texture handle'ı) için resource set: ilk kullanımda oluşturulur, kullanılmayınca silinir.
		RHI::ResourceSetHandle getResourceSet(uint64_t textureId);
		void purgeUnusedResourceSets();
		void setupRenderState(RHI::CommandList& commandList, const ImDrawData& drawData, const FrameBuffers& buffers);

		RHI::Device& m_device;
		RHI::ShaderHandle m_shader;
		RHI::PipelineHandle m_pipeline;
		RHI::SamplerHandle m_sampler;
		FrameBuffers m_frames[RHI::MaxFramesInFlight];
		std::unordered_map<uint64_t, CachedResourceSet> m_resourceSets;
		std::vector<std::byte> m_vertexStaging;
		std::vector<std::byte> m_indexStaging;
		std::vector<std::byte> m_textureStaging;
	};
}
