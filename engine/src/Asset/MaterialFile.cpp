#include "Asset/MaterialFile.h"
#include "Asset/AssetTypes.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

float MaterialFile::roughnessFromBlinnPhong(float specular, float shininess) {
	// Genişlik: Blinn-Phong üssü s ile GGX'in alpha'sı arasında s ~ 2 / alpha^2 - 2 (alpha = pürüzlülük^2).
	const float fromShininess = std::pow(2.0f / (std::max(shininess, 0.0f) + 2.0f), 0.25f);
	// Güç: metal olmayan GGX yüzeyinin parlama tepesi ~ 0.01 / alpha^2; zayıf parlama ancak geniş bir lekeyle tutar.
	const float fromSpecular = specular > 0.0f ? std::pow(0.01f / specular, 0.25f) : 1.0f;
	return std::clamp(std::max(fromShininess, fromSpecular), 0.05f, 1.0f);
}

void MaterialFile::upgradeLitVersion1(MaterialDefinition& definition) {
	if (definition.shader != BuiltinAssets::LitShader)
		return;
	const auto specular = definition.parameters.find("Specular");
	const auto shininess = definition.parameters.find("Shininess");
	if (specular == definition.parameters.end() && shininess == definition.parameters.end())
		return;
	// Sürüm 1'in varsayılanları: Specular 0.5, Shininess 32.
	const float specularValue = specular != definition.parameters.end() ? specular->second.x : 0.5f;
	const float shininessValue = shininess != definition.parameters.end() ? shininess->second.x : 32.0f;
	if (!definition.parameters.contains("Roughness"))
		definition.parameters["Roughness"] = Vector4(roughnessFromBlinnPhong(specularValue, shininessValue), 0.0f, 0.0f, 0.0f);
	definition.parameters.erase("Specular");
	definition.parameters.erase("Shininess");
}

bool MaterialFile::parse(std::string_view text, MaterialDefinition& out, std::string* error) {
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return false;
	if (!root->IsMap()) {
		if (error)
			*error = "materyal dosyası bir YAML map'i değil";
		return false;
	}
	MaterialDefinition definition;
	int64_t version = 1;
	Yaml::readKey(*root, "formatVersion", version);
	Yaml::readKey(*root, "shader", definition.shader);
	std::string alphaMode;
	if (Yaml::readKey(*root, "alphaMode", alphaMode))
		definition.alphaMode = alphaModeFromString(alphaMode);
	Yaml::readKey(*root, "doubleSided", definition.doubleSided);

	if (const YAML::Node parameters = (*root)["parameters"]; parameters && parameters.IsMap()) {
		for (const auto& entry : parameters) {
			std::string name;
			if (!Yaml::read(entry.first, name))
				continue;
			const YAML::Node& value = entry.second;
			Vector4 vector;
			if (value.IsScalar()) {
				float scalar = 0.0f;
				if (!Yaml::read(value, scalar))
					continue;
				vector.x = scalar;
			}
			else if (value.IsSequence() && value.size() >= 1 && value.size() <= 4) {
				bool valid = true;
				for (size_t i = 0; i < value.size(); ++i)
					valid &= Yaml::read(value[i], vector[static_cast<int>(i)]);
				if (!valid)
					continue;
				if (value.size() == 3)
					vector.w = 1.0f;	// [r, g, b] renkleri opak
			}
			else {
				continue;
			}
			definition.parameters[name] = vector;
		}
	}
	if (const YAML::Node textures = (*root)["textures"]; textures && textures.IsMap()) {
		for (const auto& entry : textures) {
			std::string name;
			UUID id = UUID::invalid();
			if (Yaml::read(entry.first, name) && Yaml::read(entry.second, id))
				definition.textures[name] = id;
		}
	}
	if (version < 2)
		upgradeLitVersion1(definition);
	out = std::move(definition);
	return true;
}

std::string MaterialFile::serialize(const MaterialDefinition& definition, const MaterialLayout* layout) {
	YAML::Emitter out;
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << FormatVersion;
	out << YAML::Key << "shader" << YAML::Value;
	Yaml::write(out, definition.shader);
	out << YAML::Key << "alphaMode" << YAML::Value << alphaModeName(definition.alphaMode);
	out << YAML::Key << "doubleSided" << YAML::Value << definition.doubleSided;
	out << YAML::Key << "parameters" << YAML::Value << YAML::BeginMap;
	for (const auto& [name, value] : definition.parameters) {
		out << YAML::Key << name << YAML::Value;
		int components = 4;
		if (const MaterialParameterInfo* info = layout ? layout->findParameter(name) : nullptr) {
			switch (info->type) {
			case MaterialParameterType::Float:
			case MaterialParameterType::Int:
			case MaterialParameterType::UInt: components = 1; break;
			case MaterialParameterType::Float2: components = 2; break;
			case MaterialParameterType::Float3: components = 3; break;
			default: components = 4; break;
			}
		}
		if (components == 1) {
			out << value.x;
		}
		else {
			out << YAML::Flow << YAML::BeginSeq;
			for (int i = 0; i < components; ++i)
				out << value[i];
			out << YAML::EndSeq;
		}
	}
	out << YAML::EndMap;
	out << YAML::Key << "textures" << YAML::Value << YAML::BeginMap;
	for (const auto& [name, id] : definition.textures) {
		out << YAML::Key << name << YAML::Value;
		Yaml::write(out, id);
	}
	out << YAML::EndMap;
	out << YAML::EndMap;
	return out.c_str();
}
