#include <doctest/doctest.h>
#include "Renderer/ModelLoader.h"

#include <glm/gtc/epsilon.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Catalyst;

namespace {
	std::string base64(const std::vector<unsigned char>& data) {
		static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		for (size_t i = 0; i < data.size(); i += 3) {
			const uint32_t chunk = (data[i] << 16) | ((i + 1 < data.size() ? data[i + 1] : 0) << 8) | (i + 2 < data.size() ? data[i + 2] : 0);
			out += alphabet[(chunk >> 18) & 63];
			out += alphabet[(chunk >> 12) & 63];
			out += i + 1 < data.size() ? alphabet[(chunk >> 6) & 63] : '=';
			out += i + 2 < data.size() ? alphabet[chunk & 63] : '=';
		}
		return out;
	}

	template<typename T>
	void append(std::vector<unsigned char>& bytes, const T& value) {
		const auto* begin = reinterpret_cast<const unsigned char*>(&value);
		bytes.insert(bytes.end(), begin, begin + sizeof(T));
	}

	// Türkçe karakterli bir klasörde (UTF-8 yol desteğinin testi) küçük bir .gltf: buffer data URI olarak gömülü.
	struct TempGltf {
		std::filesystem::path directory;
		std::filesystem::path path;

		explicit TempGltf(const std::string& json) {
			directory = std::filesystem::temp_directory_path() / std::filesystem::path(u8"catalyst-gltf-testleri-ğüşı");
			std::filesystem::create_directories(directory);
			path = directory / "model.gltf";
			std::ofstream(path, std::ios::binary) << json;
		}
		~TempGltf() {
			std::error_code ec;
			std::filesystem::remove_all(directory, ec);
		}
	};

	std::string triangleGltf() {
		std::vector<unsigned char> buffer;
		const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };	// XY düzleminde, +Z'den bakınca saat yönünün tersi
		for (float value : positions)
			append(buffer, value);
		for (uint16_t index : { uint16_t(0), uint16_t(1), uint16_t(2) })
			append(buffer, index);
		append(buffer, uint16_t(0));	// 4 bayta hizala
		return R"({"asset":{"version":"2.0"},
			"buffers":[{"byteLength":44,"uri":"data:application/octet-stream;base64,)" + base64(buffer) + R"("}],
			"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
			"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
			             {"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],
			"materials":[{"name":"Kirmizi","pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1],"roughnessFactor":0.25},
			              "doubleSided":true,"alphaMode":"MASK","alphaCutoff":0.3}],
			"meshes":[{"name":"Tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],
			"nodes":[{"name":"Parent","translation":[2,0,0],"children":[1]},{"name":"Child","mesh":0,"scale":[2,2,2]}],
			"scenes":[{"nodes":[0]}],"scene":0})";
	}
}

TEST_SUITE("ModelLoader") {
	TEST_CASE("gömülü buffer'lı küçük glTF: mesh, materyal, node hiyerarşisi") {
		TempGltf file(triangleGltf());
		std::string error;
		const auto model = ModelLoader::loadGLTF(file.path, &error);
		INFO(error);
		REQUIRE(model.has_value());

		REQUIRE(model->meshes.size() == 1);
		const MeshData& mesh = model->meshes[0];
		CHECK(mesh.vertices.size() == 3);
		REQUIRE(mesh.submeshes.size() == 1);
		CHECK(mesh.submeshes[0].indexCount == 3);
		CHECK(mesh.submeshes[0].materialIndex == 0);
		// NORMAL yok: düz normaller üretilir
		for (const Vertex& vertex : mesh.vertices)
			CHECK(glm::all(glm::epsilonEqual(vertex.normal, glm::vec3(0.0f, 0.0f, 1.0f), 1.0e-5f)));

		REQUIRE(model->materials.size() == 1);
		const ModelMaterial& material = model->materials[0];
		CHECK(material.name == "Kirmizi");
		CHECK(material.baseColorFactor == glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
		CHECK(material.roughnessFactor == doctest::Approx(0.25f));
		CHECK(material.doubleSided);
		CHECK(material.alphaMode == AlphaMode::Mask);
		CHECK(material.alphaCutoff == doctest::Approx(0.3f));
		CHECK(material.baseColorImage == -1);

		// Ebeveynin ötelemesi x çocuğun ölçeği
		REQUIRE(model->instances.size() == 1);
		CHECK(model->instances[0].name == "Child");
		const glm::vec3 transformed = glm::vec3(model->instances[0].transform * glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
		CHECK(glm::all(glm::epsilonEqual(transformed, glm::vec3(4.0f, 0.0f, 0.0f), 1.0e-5f)));
		CHECK(model->bounds.min.x == doctest::Approx(2.0f));
		CHECK(model->bounds.max.y == doctest::Approx(2.0f));
	}

	TEST_CASE("olmayan ya da bozuk dosya hata döner") {
		std::string error;
		CHECK_FALSE(ModelLoader::loadGLTF("yok/olmayan.gltf", &error).has_value());
		CHECK_FALSE(error.empty());

		TempGltf broken("{ bu json değil");
		error.clear();
		CHECK_FALSE(ModelLoader::loadGLTF(broken.path, &error).has_value());
		CHECK_FALSE(error.empty());
	}

	// Depodaki örnek model: görüntüler gömülü (.glb), tangent'lar dosyada. Kendi MikkTSpace çıktımız yazarınkiyle
	// (Blender/MikkTSpace) aynı yönde olmalı: glTF UV'lerinde işaret çevirmesinin doğru yapıldığının kanıtı.
	TEST_CASE("Lantern.glb: yüklenir, ürettiğimiz tangent'lar dosyadakilerle uyuşur") {
		const std::filesystem::path path = std::filesystem::path(CATALYST_TEST_REPO_DIR) / "sandbox/assets/models/Lantern/Lantern.glb";
		REQUIRE(std::filesystem::exists(path));
		std::string error;
		const auto model = ModelLoader::loadGLTF(path, &error);
		INFO(error);
		REQUIRE(model.has_value());
		CHECK(model->meshes.size() == 3);
		CHECK(model->instances.size() == 3);
		REQUIRE(model->materials.size() == 1);
		CHECK(model->materials[0].normalImage >= 0);
		CHECK(model->materials[0].emissiveImage >= 0);
		for (const Image& image : model->images)
			CHECK(image.isValid());

		size_t vertices = 0, signMatches = 0, directionMatches = 0;
		for (const MeshData& original : model->meshes) {
			MeshData regenerated = original;
			REQUIRE(regenerated.generateTangents());
			for (size_t i = 0; i < original.vertices.size(); ++i) {
				const glm::vec4& authored = original.vertices[i].tangent;
				const glm::vec4& ours = regenerated.vertices[i].tangent;
				++vertices;
				signMatches += authored.w == ours.w ? 1 : 0;
				directionMatches += glm::dot(glm::vec3(authored), glm::vec3(ours)) > 0.9f ? 1 : 0;
			}
		}
		const double signRatio = static_cast<double>(signMatches) / static_cast<double>(vertices);
		const double directionRatio = static_cast<double>(directionMatches) / static_cast<double>(vertices);
		CAPTURE(vertices);
		CAPTURE(signRatio);
		CAPTURE(directionRatio);
		CHECK(signRatio > 0.95);
		CHECK(directionRatio > 0.9);
	}
}
