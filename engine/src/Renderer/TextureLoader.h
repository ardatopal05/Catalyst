#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <string>
#include <string_view>

namespace Catalyst {
	namespace RHI { class Device; }
	struct Image;

	// Texture'ın piksellerinin anlamı (roadmap 3.3). Renk texture'ları (albedo, emissive, UI) sRGB'dir: GPU örneklerken
	// linear'a çevirir. Veri texture'ları (normal, roughness/metallic, maske) linear'dır ve olduğu gibi okunur.
	// Bunu baştan doğru yapmak Faz 10'daki PBR'ın doğru görünmesinin ön koşulu.
	enum class ColorSpace : uint8_t { SRGB, Linear };

	// Geçici yükleyici: Faz 6'da asset sistemi (import ayarları, .meta, önbellek) bunun yerini alır.
	class CATALYST_API TextureLoader {
	public:
		// Görüntüden texture; generateMips ise tam mip zinciri GPU'da üretilir. recreatePolicy: küçük/üretilmiş
		// görüntüler RetainInitialData (RHI kopyayı tutar); dosyadan gelen büyük görüntüler OwnerReuploads (sahibi,
		// cihaz yeniden kurulunca yeniden yükler; bkz. EditorAssetManager::onDeviceRecreated, docs/conventions.md §9).
		static RHI::TextureHandle create(RHI::Device& device, const Image& image, ColorSpace colorSpace, const std::string& name,
			bool generateMips = true, RHI::RecreatePolicy recreatePolicy = RHI::RecreatePolicy::RetainInitialData);

		// Dosyadan yükler (sanal yol olabilir). Okunamazsa hata log'lanır ve magenta/siyah damalı "missing texture"
		// döner (loaded = false); çağıranın ayrı bir hata yolu olmasına gerek kalmaz.
		static RHI::TextureHandle load(RHI::Device& device, std::string_view path, ColorSpace colorSpace, bool* loaded = nullptr);

		// Magenta/siyah damalı görüntü (Faz 6'da built-in asset olacak).
		static Image createMissingImage();
	};
}
