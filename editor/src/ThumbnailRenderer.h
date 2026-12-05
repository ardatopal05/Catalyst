#pragma once
#include <Catalyst.h>

#include <memory>
#include <unordered_map>
#include <vector>

namespace Catalyst::Editor {
	struct EditorContext;

	// Project panelinin önizlemeleri (roadmap 7.3): materyal (küre üzerinde), mesh ve modeller küçük bir önizleme
	// sahnesinde SceneRenderer ile çizilir ve önbelleklenir. Texture'ların önizlemesi kendileri (burada değil).
	// Frame başına en fazla bir önizleme çizilir (SceneRenderer'ın görünüm yuvaları ve frame bütçesi için).
	class ThumbnailRenderer {
	public:
		static constexpr uint32_t Size = 128;

		// Hazırsa önizlemenin texture'ı (ImGui::Image), değilse geçersiz; ilk istekte sıraya girer. Asset'ler değişince
		// (yükleme bitti, materyal düzenlendi) yeniden çizilir.
		RHI::TextureHandle get(EditorContext& context, UUID asset);
		// EditorLayer::onUpdate'te, görünümlerden sonra.
		void render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void destroy(RHI::Device& device);
	private:
		struct Entry {
			RenderTarget display;	// son görüntü (UNorm)
			uint64_t generation = 0;	// çizildiğindeki asset nesli
			bool ready = false;
		};
		bool buildPreview(EditorContext& context, UUID asset, AABB& bounds);

		std::unordered_map<UUID, std::unique_ptr<Entry>> m_entries;
		std::vector<UUID> m_queue;
		std::unique_ptr<Scene> m_scene;
	};
}
