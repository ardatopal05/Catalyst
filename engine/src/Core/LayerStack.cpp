#include "Core/LayerStack.h"

#include <algorithm>

using namespace Catalyst;

Layer* LayerStack::pushLayer(std::unique_ptr<Layer> layer) {
	Layer* raw = layer.get();
	m_layers.insert(m_layers.begin() + static_cast<std::ptrdiff_t>(m_layerInsertIndex), std::move(layer));
	++m_layerInsertIndex;
	return raw;
}

Layer* LayerStack::pushOverlay(std::unique_ptr<Layer> overlay) {
	Layer* raw = overlay.get();
	m_layers.push_back(std::move(overlay));
	return raw;
}

std::unique_ptr<Layer> LayerStack::popLayer(Layer* layer) {
	const auto end = m_layers.begin() + static_cast<std::ptrdiff_t>(m_layerInsertIndex);
	auto it = std::find_if(m_layers.begin(), end, [layer](const auto& l) { return l.get() == layer; });
	if (it == end)
		return nullptr;
	std::unique_ptr<Layer> owned = std::move(*it);
	m_layers.erase(it);
	--m_layerInsertIndex;
	return owned;
}

std::unique_ptr<Layer> LayerStack::popOverlay(Layer* overlay) {
	const auto begin = m_layers.begin() + static_cast<std::ptrdiff_t>(m_layerInsertIndex);
	auto it = std::find_if(begin, m_layers.end(), [overlay](const auto& l) { return l.get() == overlay; });
	if (it == m_layers.end())
		return nullptr;
	std::unique_ptr<Layer> owned = std::move(*it);
	m_layers.erase(it);
	return owned;
}

std::unique_ptr<Layer> LayerStack::popTop() {
	if (m_layers.empty())
		return nullptr;
	std::unique_ptr<Layer> owned = std::move(m_layers.back());
	m_layers.pop_back();
	if (m_layerInsertIndex > m_layers.size())
		m_layerInsertIndex = m_layers.size();
	return owned;
}
