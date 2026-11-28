#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <string>

namespace Catalyst {
	namespace RHI { class Device; }

	// Offscreen render hedefi: color (+ isteğe bağlı depth) texture'ı (roadmap 3.5). Sahne her zaman buna çizilir;
	// sonuç swapchain'e kopyalanır ya da bir ImGui penceresinde gösterilir. Çizildiği alan boyutlanınca resize ile
	// yeniden oluşturulur; eski texture'lar ertelenmiş silinir (GPU hâlâ okuyor olabilir).
	class CATALYST_API RenderTarget {
	public:
		struct Desc {
			RHI::Format colorFormat = RHI::Format::R16G16B16A16_Float;
			RHI::Format depthFormat = RHI::Format::D32_Float;	// Unknown: depth yok
			std::string name = "RenderTarget";
		};

		RenderTarget() = default;
		explicit RenderTarget(Desc desc) : m_desc(std::move(desc)) {}

		// Boyut değiştiyse (ya da henüz yoksa) texture'ları oluşturur. Yeniden oluşturulduysa true. 0 boyut yok sayılır.
		bool resize(RHI::Device& device, uint32_t width, uint32_t height);
		void destroy(RHI::Device& device);

		bool isValid() const { return m_color.isValid(); }
		RHI::TextureHandle getColor() const { return m_color; }
		RHI::TextureHandle getDepth() const { return m_depth; }
		uint32_t getWidth() const { return m_width; }
		uint32_t getHeight() const { return m_height; }
		float getAspectRatio() const { return m_height > 0 ? static_cast<float>(m_width) / static_cast<float>(m_height) : 1.0f; }
		const Desc& getDesc() const { return m_desc; }

		// Bu hedefe çizen bir pass'in tanımı (color ve depth temizlenir).
		RHI::RenderingInfo makeRenderingInfo(const RHI::ClearColor& clearColor = {}) const;
	private:
		Desc m_desc;
		RHI::TextureHandle m_color;
		RHI::TextureHandle m_depth;
		uint32_t m_width = 0, m_height = 0;
	};
}
