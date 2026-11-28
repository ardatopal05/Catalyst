#pragma once
#include "Core/Base.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Catalyst {
	// Sanal yollar: kod mutlak yol bilmez.
	//
	//   engine://shaders/Default.vert   -> motorun asset klasörü (engine/assets)
	//   project://Assets/Scenes/Main    -> kullanıcı projesinin kökü (Faz 7'ye kadar: çalışma dizini)
	//
	// "scheme://" içermeyen yollar işletim sistemi yolu olarak olduğu gibi kullanılır.
	class CATALYST_API FileSystem {
	public:
		// engine:// ve project:// köklerini çözer ve bağlar. Application başlatırken çağırır.
		// projectRoot boşsa (ya da yoksa) project:// çalışma dizinine bağlanır.
		static void init(const std::filesystem::path& projectRoot = {});
		static void shutdown();

		// scheme -> kök klasör eşlemesi ekler ya da değiştirir (scheme "://" olmadan: "engine").
		static void mount(std::string_view scheme, const std::filesystem::path& root);
		static void unmount(std::string_view scheme);
		static bool isMounted(std::string_view scheme);
		static std::optional<std::filesystem::path> getMountRoot(std::string_view scheme);

		// Sanal yolu gerçek yola çevirir. Bilinmeyen scheme ya da kökün dışına çıkan yol ("..") için boş path döner.
		static std::filesystem::path resolve(std::string_view virtualPath);
		static bool isVirtualPath(std::string_view path);

		static bool exists(std::string_view virtualPath);
		// Dosyanın tamamını okur (binary). Okunamazsa std::nullopt.
		static std::optional<std::string> readText(std::string_view virtualPath);

		static constexpr std::string_view EngineScheme = "engine";
		static constexpr std::string_view ProjectScheme = "project";
	};
}
