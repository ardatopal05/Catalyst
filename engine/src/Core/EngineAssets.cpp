#include "Core/EngineAssets.h"
#include "Core/Log/EngineLog.h"

namespace Catalyst {
	static std::filesystem::path resolveEngineAssetRoot() {
#ifdef CATALYST_ENGINE_ASSET_DIR
		std::filesystem::path fromDefine = CATALYST_ENGINE_ASSET_DIR;
		if (std::filesystem::exists(fromDefine))
			return fromDefine;
		CATALYST_CORE_WARN("CATALYST_ENGINE_ASSET_DIR ('{0}') bulunamadı, çalışma dizinine göre aranacak.", fromDefine.string());
#endif
		std::filesystem::path dir = std::filesystem::current_path();
		for (int i = 0; i < 6; ++i) {
			std::filesystem::path candidate = dir / "engine" / "assets";
			if (std::filesystem::exists(candidate))
				return candidate;
			if (!dir.has_parent_path() || dir == dir.parent_path())
				break;
			dir = dir.parent_path();
		}

		CATALYST_CORE_ERROR("Engine asset kök dizini bulunamadı! CATALYST_ENGINE_ASSET_DIR tanımını kontrol et.");
		return std::filesystem::path("engine/assets");
	}

	const std::filesystem::path& getEngineAssetRoot() {
		static const std::filesystem::path root = [] {
			// Define'dan gelen yol '/' içerir; platformun ayırıcısına normalize et (log'larda karışık ayırıcı olmasın).
			std::filesystem::path resolved = resolveEngineAssetRoot().lexically_normal();
			CATALYST_CORE_TRACE("Engine asset kök dizini: {0}", resolved.string());
			return resolved;
		}();
		return root;
	}
}