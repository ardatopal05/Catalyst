#pragma once

namespace Catalyst {
	// Uygulama başlarken seçilir ve çalışırken değişmez (roadmap 2.7).
	enum class GraphicsAPI {
		None = 0,
		OpenGL,
		Vulkan,		// Faz 4
		Direct3D12	// Faz 11
	};

	constexpr const char* toString(GraphicsAPI api) {
		switch (api) {
		case GraphicsAPI::None:       return "None";
		case GraphicsAPI::OpenGL:     return "OpenGL";
		case GraphicsAPI::Vulkan:     return "Vulkan";
		case GraphicsAPI::Direct3D12: return "Direct3D12";
		}
		return "Unknown";
	}
}
