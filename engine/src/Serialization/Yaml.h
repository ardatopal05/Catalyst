#pragma once
#include "Core/Base.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Math/Vector4.h"
#include "Catalyst/UUID.h"

#include <yaml-cpp/yaml.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// YAML okuma/yazma yardımcıları (yaml-cpp; roadmap 6.2). yaml-cpp yalnızca motorun içinde, .cpp'lerde ve bu başlıkta.
// yaml-cpp hatalı girdide exception fırlatır; dosya/metin yükleme burada sarılır (conventions §7). Node'lardan okuma
// için kullanılan read() fonksiyonları exception fırlatmaz: değer yoksa ya da tipi yanlışsa false döner.
namespace Catalyst::Yaml {
	// 16 hex hane ("CA7A11570000A001"): okunaklı ve YAML'ın sayıya çevirmeye çalışmayacağı biçimde tırnaklı yazılır.
	CATALYST_API std::string formatUUID(UUID id);
	CATALYST_API bool parseUUID(std::string_view text, UUID& out);

	CATALYST_API std::optional<YAML::Node> loadFile(const std::filesystem::path& path, std::string* error = nullptr);
	CATALYST_API std::optional<YAML::Node> loadString(std::string_view text, std::string* error = nullptr);
	// Önce geçici dosyaya yazar, sonra yerine taşır: yarım kalmış dosya bırakmaz.
	CATALYST_API bool writeFile(const std::filesystem::path& path, std::string_view text, std::string* error = nullptr);

	CATALYST_API void write(YAML::Emitter& out, const Vector2& value);
	CATALYST_API void write(YAML::Emitter& out, const Vector3& value);
	CATALYST_API void write(YAML::Emitter& out, const Vector4& value);
	CATALYST_API void write(YAML::Emitter& out, const Quaternion& value);
	CATALYST_API void write(YAML::Emitter& out, const Color& value);
	CATALYST_API void write(YAML::Emitter& out, UUID value);

	CATALYST_API bool read(const YAML::Node& node, bool& out);
	CATALYST_API bool read(const YAML::Node& node, int64_t& out);
	CATALYST_API bool read(const YAML::Node& node, uint64_t& out);
	CATALYST_API bool read(const YAML::Node& node, double& out);
	CATALYST_API bool read(const YAML::Node& node, float& out);
	CATALYST_API bool read(const YAML::Node& node, std::string& out);
	CATALYST_API bool read(const YAML::Node& node, Vector2& out);
	CATALYST_API bool read(const YAML::Node& node, Vector3& out);
	CATALYST_API bool read(const YAML::Node& node, Vector4& out);
	CATALYST_API bool read(const YAML::Node& node, Quaternion& out);
	CATALYST_API bool read(const YAML::Node& node, Color& out);
	CATALYST_API bool read(const YAML::Node& node, UUID& out);

	// node[key] varsa okur; yoksa out değişmez (varsayılan değer kalır).
	template<typename T>
	bool readKey(const YAML::Node& node, const char* key, T& out) {
		if (!node.IsMap())
			return false;
		const YAML::Node child = node[key];
		return child && read(child, out);
	}
}
