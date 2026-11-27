#pragma once
#include "Core/Base.h"
#include "Core/Layer.h"

#include <memory>
#include <vector>

namespace Catalyst {
	// Layer'ların sahibi. Sıra (alttan üste): [ normal layer'lar ... | overlay'ler ... ].
	// Overlay'ler (ImGui, debug UI) her zaman normal layer'ların üstündedir.
	//
	// Yalnızca bir kapsayıcıdır: onAttach/onDetach çağırmaz (bunu Application yapar).
	class CATALYST_API LayerStack {
	public:
		LayerStack() = default;
		~LayerStack() = default;
		LayerStack(const LayerStack&) = delete;
		LayerStack& operator=(const LayerStack&) = delete;

		// Normal layer'ların en üstüne (overlay'lerin altına) ekler.
		Layer* pushLayer(std::unique_ptr<Layer> layer);
		// En üste ekler.
		Layer* pushOverlay(std::unique_ptr<Layer> overlay);

		// Layer'ı yığından çıkarır ve sahipliğini geri verir. Bulunamazsa nullptr.
		std::unique_ptr<Layer> popLayer(Layer* layer);
		std::unique_ptr<Layer> popOverlay(Layer* overlay);

		// En üstteki layer'ı (overlay'ler dahil) çıkarır. Yığın boşsa nullptr.
		std::unique_ptr<Layer> popTop();

		size_t size() const { return m_layers.size(); }
		bool empty() const { return m_layers.empty(); }
		size_t getOverlayCount() const { return m_layers.size() - m_layerInsertIndex; }

		// index 0 = en alttaki layer.
		Layer* operator[](size_t index) const { return m_layers[index].get(); }
	private:
		std::vector<std::unique_ptr<Layer>> m_layers;
		// Normal layer'ların bittiği, overlay'lerin başladığı konum.
		size_t m_layerInsertIndex = 0;
	};
}
