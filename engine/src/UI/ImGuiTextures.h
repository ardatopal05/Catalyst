#pragma once
#include "RHI/RHITypes.h"

#include <imgui/imgui.h>

namespace Catalyst::UI {
	// ImTextureID = RHI texture handle'ı (roadmap 3.1). Böylece ImGui::Image her backend'de aynı şekilde çalışır ve
	// cihaz yeniden oluşturulduğunda da geçerli kalır. 0, ImGui'de "geçersiz" olduğu için index bir kaydırılır.
	inline ImTextureID toImTextureID(RHI::TextureHandle texture) {
		if (!texture.isValid())
			return ImTextureID_Invalid;
		return (static_cast<ImTextureID>(texture.generation) << 32) | (static_cast<ImTextureID>(texture.index) + 1);
	}

	inline RHI::TextureHandle fromImTextureID(ImTextureID id) {
		RHI::TextureHandle texture;
		const auto low = static_cast<uint32_t>(id & 0xFFFFFFFFull);
		if (id == ImTextureID_Invalid || low == 0)
			return texture;
		texture.index = low - 1;
		texture.generation = static_cast<uint32_t>(id >> 32);
		return texture;
	}

	// ImGui::Image(UI::textureRef(handle), size) için kısayol.
	inline ImTextureRef textureRef(RHI::TextureHandle texture) { return ImTextureRef(toImTextureID(texture)); }
}
