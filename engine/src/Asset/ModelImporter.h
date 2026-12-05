#pragma once
#include "Core/Base.h"
#include "Renderer/ModelLoader.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Catalyst {
	// glTF import'u + Library önbelleği (roadmap 6.3). glTF'in ayrıştırılması, tangent üretimi (MikkTSpace) ve mesh'lerin
	// birleştirilmesi pahalıdır: sonucu ikili bir dosyaya yazılır (project://Library/Imported/<kimlik>.cmodel).
	// Kaynak dosya (boyut + değişme zamanı) ve önbellek biçimi değişmediyse bir sonraki açılışta glTF hiç okunmaz.
	// Görüntüler önbellekte dosyadaki (PNG/JPG) haliyle durur ve her seferinde çözülür.
	class CATALYST_API ModelImporter {
	public:
		static constexpr uint32_t CacheVersion = 3;	// 2: node hiyerarşisi, skin'ler, animasyonlar; 3: ortam kapatma ve ışıma gücü

		// Görüntüler çözülmüş halde döner. fromCache: sonuç önbellekten mi geldi.
		static std::optional<ModelData> import(const std::filesystem::path& source, const std::filesystem::path& cacheFile,
			std::string* error = nullptr, bool* fromCache = nullptr);

		static bool writeCache(const std::filesystem::path& cacheFile, const std::filesystem::path& source, const ModelData& model);
		static std::optional<ModelData> readCache(const std::filesystem::path& cacheFile, const std::filesystem::path& source);
	};
}
