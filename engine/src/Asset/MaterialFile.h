#pragma once
#include "Core/Base.h"
#include "Renderer/GpuMaterial.h"

#include <string>
#include <string_view>

namespace Catalyst {
	// Materyal dosyası (.cmat, YAML; roadmap 6.2/6.4):
	//
	//   formatVersion: 1
	//   shader: "CA7A11570000D001"        # varsayılan Lit shader'ı
	//   alphaMode: Opaque
	//   doubleSided: false
	//   parameters:
	//     BaseColor: [0.9, 0.2, 0.1, 1]   # renkler renk seçicide görünen (sRGB) değerle
	//     Specular: 0.4
	//   textures:
	//     AlbedoMap: "9F3A4C2B11D07E55"    # texture asset'inin kimliği
	namespace MaterialFile {
		inline constexpr uint32_t FormatVersion = 1;

		CATALYST_API bool parse(std::string_view text, MaterialDefinition& out, std::string* error = nullptr);
		// layout verilirse parametreler shader'daki boyutlarıyla (skaler, 2, 3, 4 bileşen) yazılır.
		CATALYST_API std::string serialize(const MaterialDefinition& definition, const MaterialLayout* layout = nullptr);
	}
}
