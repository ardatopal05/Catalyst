#include "Serialization/Yaml.h"

#include <charconv>
#include <format>
#include <fstream>
#include <sstream>
#include <system_error>

using namespace Catalyst;

std::string Yaml::formatUUID(UUID id) {
	return std::format("{:016X}", id.getValue());
}

bool Yaml::parseUUID(std::string_view text, UUID& out) {
	if (text.starts_with("0x") || text.starts_with("0X"))
		text.remove_prefix(2);
	uint64_t value = 0;
	const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
	if (ec != std::errc() || end != text.data() + text.size())
		return false;
	out = UUID(value);
	return true;
}

std::optional<YAML::Node> Yaml::loadString(std::string_view text, std::string* error) {
	try {
		return YAML::Load(std::string(text));
	}
	catch (const YAML::Exception& exception) {
		if (error)
			*error = exception.what();
		return std::nullopt;
	}
}

std::optional<YAML::Node> Yaml::loadFile(const std::filesystem::path& path, std::string* error) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		if (error)
			*error = "dosya açılamadı";
		return std::nullopt;
	}
	std::ostringstream text;
	text << file.rdbuf();
	return loadString(text.str(), error);
}

bool Yaml::writeFile(const std::filesystem::path& path, std::string_view text, std::string* error) {
	std::error_code ec;
	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path(), ec);
	std::filesystem::path temporary = path;
	temporary += ".tmp";
	{
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		if (!file) {
			if (error)
				*error = "dosya yazılamadı";
			return false;
		}
		file.write(text.data(), static_cast<std::streamsize>(text.size()));
		if (!text.ends_with('\n'))
			file.put('\n');
		if (!file) {
			if (error)
				*error = "dosya yazılamadı";
			return false;
		}
	}
	std::filesystem::rename(temporary, path, ec);
	if (ec) {
		std::filesystem::remove(temporary, ec);
		if (error)
			*error = "dosya yerine taşınamadı (başka bir program açmış olabilir)";
		return false;
	}
	return true;
}

namespace {
	void writeFloats(YAML::Emitter& out, std::initializer_list<float> values) {
		out << YAML::Flow << YAML::BeginSeq;
		for (float value : values)
			out << value;
		out << YAML::EndSeq;
	}

	template<size_t N>
	bool readFloats(const YAML::Node& node, float (&out)[N]) {
		if (!node.IsSequence() || node.size() != N)
			return false;
		float values[N];
		for (size_t i = 0; i < N; ++i) {
			if (!Yaml::read(node[i], values[i]))
				return false;
		}
		for (size_t i = 0; i < N; ++i)
			out[i] = values[i];
		return true;
	}

	template<typename T>
	bool readScalar(const YAML::Node& node, T& out) {
		if (!node.IsScalar())
			return false;
		T value{};
		if (!YAML::convert<T>::decode(node, value))
			return false;
		out = value;
		return true;
	}
}

void Yaml::write(YAML::Emitter& out, const Vector2& value) { writeFloats(out, { value.x, value.y }); }
void Yaml::write(YAML::Emitter& out, const Vector3& value) { writeFloats(out, { value.x, value.y, value.z }); }
void Yaml::write(YAML::Emitter& out, const Vector4& value) { writeFloats(out, { value.x, value.y, value.z, value.w }); }
void Yaml::write(YAML::Emitter& out, const Quaternion& value) { writeFloats(out, { value.x, value.y, value.z, value.w }); }
void Yaml::write(YAML::Emitter& out, const Color& value) { writeFloats(out, { value.r, value.g, value.b, value.a }); }
void Yaml::write(YAML::Emitter& out, UUID value) { out << YAML::DoubleQuoted << formatUUID(value); }

bool Yaml::read(const YAML::Node& node, bool& out) { return readScalar(node, out); }
bool Yaml::read(const YAML::Node& node, int64_t& out) { return readScalar(node, out); }
bool Yaml::read(const YAML::Node& node, uint64_t& out) { return readScalar(node, out); }
bool Yaml::read(const YAML::Node& node, double& out) { return readScalar(node, out); }
bool Yaml::read(const YAML::Node& node, float& out) { return readScalar(node, out); }
bool Yaml::read(const YAML::Node& node, std::string& out) { return readScalar(node, out); }

bool Yaml::read(const YAML::Node& node, Vector2& out) {
	float values[2];
	if (!readFloats(node, values))
		return false;
	out = { values[0], values[1] };
	return true;
}

bool Yaml::read(const YAML::Node& node, Vector3& out) {
	float values[3];
	if (!readFloats(node, values))
		return false;
	out = { values[0], values[1], values[2] };
	return true;
}

bool Yaml::read(const YAML::Node& node, Vector4& out) {
	float values[4];
	if (!readFloats(node, values))
		return false;
	out = { values[0], values[1], values[2], values[3] };
	return true;
}

bool Yaml::read(const YAML::Node& node, Quaternion& out) {
	float values[4];
	if (!readFloats(node, values))
		return false;
	out = { values[0], values[1], values[2], values[3] };
	return true;
}

bool Yaml::read(const YAML::Node& node, Color& out) {
	// [r, g, b] da kabul edilir (alfa 1).
	if (node.IsSequence() && node.size() == 3) {
		float values[3];
		if (!readFloats(node, values))
			return false;
		out = { values[0], values[1], values[2], 1.0f };
		return true;
	}
	float values[4];
	if (!readFloats(node, values))
		return false;
	out = { values[0], values[1], values[2], values[3] };
	return true;
}

bool Yaml::read(const YAML::Node& node, UUID& out) {
	std::string text;
	return read(node, text) && parseUUID(text, out);
}
