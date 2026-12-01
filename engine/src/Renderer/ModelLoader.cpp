#include "Renderer/ModelLoader.h"
#include "Core/FileSystem/PathText.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#define CGLTF_IMPLEMENTATION
#include <cgltf/cgltf.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <execution>
#include <format>
#include <fstream>
#include <numeric>
#include <span>

using namespace Catalyst;

namespace {
	// cgltf dosyaları fopen ile açar; Windows'ta UTF-8 (ör. Türkçe karakterli) yollar için kendi okuyucumuz.
	std::filesystem::path fromUtf8(const char* path) {
		return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(path)));
	}

	cgltf_result readFile(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size, void** data) {
		std::ifstream file(fromUtf8(path), std::ios::binary | std::ios::ate);
		if (!file)
			return cgltf_result_file_not_found;
		const auto length = static_cast<size_t>(file.tellg());
		void* memory = std::malloc(std::max<size_t>(length, 1));
		if (!memory)
			return cgltf_result_out_of_memory;
		file.seekg(0);
		file.read(static_cast<char*>(memory), static_cast<std::streamsize>(length));
		if (!file) {
			std::free(memory);
			return cgltf_result_io_error;
		}
		*size = length;
		*data = memory;
		return cgltf_result_success;
	}

	void releaseFile(const cgltf_memory_options*, const cgltf_file_options*, void* data) {
		std::free(data);
	}

	const char* resultName(cgltf_result result) {
		switch (result) {
		case cgltf_result_data_too_short:   return "veri kısa";
		case cgltf_result_unknown_format:   return "bilinmeyen format";
		case cgltf_result_invalid_json:     return "geçersiz JSON";
		case cgltf_result_invalid_gltf:     return "geçersiz glTF";
		case cgltf_result_invalid_options:  return "geçersiz seçenekler";
		case cgltf_result_file_not_found:   return "dosya bulunamadı";
		case cgltf_result_io_error:         return "okuma hatası";
		case cgltf_result_out_of_memory:    return "bellek yetersiz";
		case cgltf_result_legacy_gltf:      return "eski glTF 1.0";
		default:                            return "bilinmeyen hata";
		}
	}

	const cgltf_accessor* findAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type, int index = 0) {
		for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
			const cgltf_attribute& attribute = primitive.attributes[i];
			if (attribute.type == type && attribute.index == index)
				return attribute.data;
		}
		return nullptr;
	}

	// Accessor'ı float'lara açar (normalize tamsayılar, sparse accessor'lar dahil).
	std::vector<float> unpack(const cgltf_accessor* accessor, size_t components) {
		std::vector<float> values(accessor->count * components);
		cgltf_accessor_unpack_floats(accessor, values.data(), values.size());
		return values;
	}

	int imageIndexOf(const cgltf_data* data, const cgltf_texture_view& view, const std::string& material, const char* slot) {
		if (!view.texture)
			return -1;
		if (!view.texture->image) {
			CATALYST_CORE_WARN("glTF: '{0}' materyalinin {1} texture'ı desteklenmeyen bir formatta (ör. KTX2/WebP); atlanıyor.", material, slot);
			return -1;
		}
		if (view.texcoord != 0)
			CATALYST_CORE_WARN("glTF: '{0}' {1} TEXCOORD_{2} kullanıyor; yalnızca TEXCOORD_0 destekleniyor.", material, slot, view.texcoord);
		return static_cast<int>(cgltf_image_index(data, view.texture->image));
	}

	// Bir görüntünün sıkıştırılmış baytları: .glb'de buffer view, .gltf'te harici dosya ya da data URI.
	std::vector<std::byte> readImageBytes(const cgltf_options& options, const cgltf_image& image, const std::filesystem::path& baseDirectory, std::string& error) {
		if (image.buffer_view) {
			const cgltf_buffer_view& view = *image.buffer_view;
			if (!view.buffer || !view.buffer->data) {
				error = "buffer yüklenmemiş";
				return {};
			}
			const auto* begin = static_cast<const std::byte*>(view.buffer->data) + view.offset;
			return { begin, begin + view.size };
		}
		if (!image.uri) {
			error = "kaynağı yok";
			return {};
		}
		if (std::strncmp(image.uri, "data:", 5) == 0) {
			const char* comma = std::strstr(image.uri, ";base64,");
			if (!comma) {
				error = "desteklenmeyen data URI";
				return {};
			}
			const char* base64 = comma + 8;
			const size_t length = std::strlen(base64);
			size_t padding = 0;
			if (length >= 1 && base64[length - 1] == '=') ++padding;
			if (length >= 2 && base64[length - 2] == '=') ++padding;
			const size_t size = length / 4 * 3 - padding;
			void* decoded = nullptr;
			if (cgltf_load_buffer_base64(&options, size, base64, &decoded) != cgltf_result_success) {
				error = "base64 çözülemedi";
				return {};
			}
			std::vector<std::byte> bytes(static_cast<const std::byte*>(decoded), static_cast<const std::byte*>(decoded) + size);
			std::free(decoded);
			return bytes;
		}
		std::string uri = image.uri;
		cgltf_decode_uri(uri.data());
		uri.resize(std::strlen(uri.c_str()));
		std::ifstream file(baseDirectory / fromUtf8(uri.c_str()), std::ios::binary | std::ios::ate);
		if (!file) {
			error = std::format("dosya açılamadı ({})", uri);
			return {};
		}
		std::vector<std::byte> bytes(static_cast<size_t>(file.tellg()));
		file.seekg(0);
		file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		return bytes;
	}

	// Bir glTF primitive'ini (tek materyalli parça) yerel köşe/indeks listesine okur.
	bool readPrimitive(const cgltf_primitive& primitive, MeshData& out, std::string& warning) {
		const cgltf_accessor* positions = findAttribute(primitive, cgltf_attribute_type_position);
		if (!positions || positions->count == 0) {
			warning = "POSITION yok";
			return false;
		}
		const size_t count = positions->count;
		out.vertices.resize(count);

		const std::vector<float> p = unpack(positions, 3);
		for (size_t i = 0; i < count; ++i)
			out.vertices[i].position = { p[i * 3], p[i * 3 + 1], p[i * 3 + 2] };

		const cgltf_accessor* normals = findAttribute(primitive, cgltf_attribute_type_normal);
		if (normals && normals->count == count) {
			const std::vector<float> n = unpack(normals, 3);
			for (size_t i = 0; i < count; ++i)
				out.vertices[i].normal = { n[i * 3], n[i * 3 + 1], n[i * 3 + 2] };
		}
		const cgltf_accessor* uvs = findAttribute(primitive, cgltf_attribute_type_texcoord);
		if (uvs && uvs->count == count) {
			const std::vector<float> t = unpack(uvs, 2);
			for (size_t i = 0; i < count; ++i)
				out.vertices[i].uv = { t[i * 2], t[i * 2 + 1] };
		}
		const cgltf_accessor* tangents = findAttribute(primitive, cgltf_attribute_type_tangent);
		const bool hasTangents = tangents && tangents->count == count;
		if (hasTangents) {
			const std::vector<float> t = unpack(tangents, 4);
			for (size_t i = 0; i < count; ++i)
				out.vertices[i].tangent = { t[i * 4], t[i * 4 + 1], t[i * 4 + 2], t[i * 4 + 3] < 0.0f ? -1.0f : 1.0f };
		}

		if (primitive.indices) {
			out.indices.resize(primitive.indices->count);
			for (size_t i = 0; i < out.indices.size(); ++i) {
				const size_t index = cgltf_accessor_read_index(primitive.indices, i);
				if (index >= count) {
					warning = "sınır dışı indeks";
					return false;
				}
				out.indices[i] = static_cast<uint32_t>(index);
			}
		}
		else {
			out.indices.resize(count);
			std::iota(out.indices.begin(), out.indices.end(), 0u);
		}
		if (out.indices.size() % 3 != 0) {
			warning = "üçgen sayısı tam değil";
			return false;
		}

		// glTF: normal yoksa düz normaller; tangent yoksa MikkTSpace.
		if (!(normals && normals->count == count))
			out.generateFlatNormals();
		if (!hasTangents && uvs)
			out.generateTangents();
		return true;
	}

	void collectInstances(const cgltf_data* data, const cgltf_node* node, ModelData& model) {
		if (node->mesh) {
			float matrix[16];
			cgltf_node_transform_world(node, matrix);
			ModelInstance instance;
			instance.meshIndex = static_cast<uint32_t>(cgltf_mesh_index(data, node->mesh));
			instance.transform = glm::make_mat4(matrix);
			instance.name = node->name ? node->name : (node->mesh->name ? node->mesh->name : "");
			model.instances.push_back(std::move(instance));
		}
		for (cgltf_size i = 0; i < node->children_count; ++i)
			collectInstances(data, node->children[i], model);
	}
}

std::optional<ModelData> ModelLoader::loadGLTF(const std::filesystem::path& path, std::string* error) {
	CATALYST_PROFILE_FUNCTION();
	const auto fail = [&](std::string message) -> std::optional<ModelData> {
		if (error) *error = std::move(message);
		return std::nullopt;
	};

	cgltf_options options{};
	options.file.read = readFile;
	options.file.release = releaseFile;
	const std::u8string utf8Path = path.u8string();
	const char* pathString = reinterpret_cast<const char*>(utf8Path.c_str());

	cgltf_data* data = nullptr;
	cgltf_result result = cgltf_parse_file(&options, pathString, &data);
	if (result != cgltf_result_success)
		return fail(std::format("ayrıştırılamadı: {}", resultName(result)));
	std::unique_ptr<cgltf_data, decltype(&cgltf_free)> guard(data, cgltf_free);

	result = cgltf_load_buffers(&options, data, pathString);
	if (result != cgltf_result_success)
		return fail(std::format("buffer'lar yüklenemedi: {}", resultName(result)));
	if (cgltf_validate(data) != cgltf_result_success)
		return fail("glTF doğrulaması başarısız (bozuk dosya?)");
	for (cgltf_size i = 0; i < data->extensions_required_count; ++i)
		CATALYST_CORE_WARN("glTF '{0}': zorunlu eklenti '{1}' desteklenmiyor; model yanlış görünebilir.", PathText::toUtf8(path.filename()), data->extensions_required[i]);

	ModelData model;

	// Görüntüler: çözme (JPG/PNG) en pahalı kısım, paralel yapılır.
	{
		CATALYST_PROFILE_SCOPE("ModelLoader::DecodeImages");
		const std::filesystem::path baseDirectory = path.parent_path();
		model.images.resize(data->images_count);
		model.imageNames.resize(data->images_count);
		model.encodedImages.resize(data->images_count);
		std::vector<size_t> indices(data->images_count);
		std::iota(indices.begin(), indices.end(), size_t{ 0 });
		std::vector<std::string> errors(data->images_count);
		std::for_each(std::execution::par, indices.begin(), indices.end(), [&](size_t i) {
			const cgltf_image& image = data->images[i];
			std::vector<std::byte> bytes = readImageBytes(options, image, baseDirectory, errors[i]);
			if (bytes.empty())
				return;
			if (std::optional<Image> decoded = Image::loadFromMemory(bytes, &errors[i]))
				model.images[i] = std::move(*decoded);
			model.encodedImages[i] = std::move(bytes);	// import önbelleği için (Asset/ModelImporter)
		});
		for (size_t i = 0; i < data->images_count; ++i) {
			model.imageNames[i] = data->images[i].name ? data->images[i].name : (data->images[i].uri ? data->images[i].uri : std::format("image{}", i));
			if (!model.images[i].isValid())
				CATALYST_CORE_WARN("glTF '{0}': görüntü '{1}' yüklenemedi: {2}", PathText::toUtf8(path.filename()), model.imageNames[i], errors[i]);
		}
	}

	// Materyaller
	for (cgltf_size i = 0; i < data->materials_count; ++i) {
		const cgltf_material& source = data->materials[i];
		ModelMaterial material;
		material.name = source.name ? source.name : std::format("material{}", i);
		if (source.has_pbr_metallic_roughness) {
			const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
			material.baseColorFactor = glm::make_vec4(pbr.base_color_factor);
			material.metallicFactor = pbr.metallic_factor;
			material.roughnessFactor = pbr.roughness_factor;
			material.baseColorImage = imageIndexOf(data, pbr.base_color_texture, material.name, "baseColor");
			material.metallicRoughnessImage = imageIndexOf(data, pbr.metallic_roughness_texture, material.name, "metallicRoughness");
		}
		material.normalImage = imageIndexOf(data, source.normal_texture, material.name, "normal");
		material.normalScale = source.normal_texture.texture ? source.normal_texture.scale : 1.0f;
		material.occlusionImage = imageIndexOf(data, source.occlusion_texture, material.name, "occlusion");
		material.emissiveImage = imageIndexOf(data, source.emissive_texture, material.name, "emissive");
		material.emissiveFactor = glm::make_vec3(source.emissive_factor);
		if (source.has_emissive_strength)
			material.emissiveFactor *= source.emissive_strength.emissive_strength;
		material.alphaMode = source.alpha_mode == cgltf_alpha_mode_mask ? AlphaMode::Mask
			: source.alpha_mode == cgltf_alpha_mode_blend ? AlphaMode::Blend : AlphaMode::Opaque;
		material.alphaCutoff = source.alpha_cutoff;
		material.doubleSided = source.double_sided;
		model.materials.push_back(std::move(material));
	}
	const auto defaultMaterial = static_cast<uint32_t>(model.materials.size());
	bool usesDefaultMaterial = false;

	// Mesh'ler: her glTF mesh'i bir MeshData, her primitive bir submesh.
	{
		CATALYST_PROFILE_SCOPE("ModelLoader::Meshes");
		for (cgltf_size m = 0; m < data->meshes_count; ++m) {
			const cgltf_mesh& source = data->meshes[m];
			MeshData mesh;
			for (cgltf_size p = 0; p < source.primitives_count; ++p) {
				const cgltf_primitive& primitive = source.primitives[p];
				const std::string meshName = source.name ? source.name : std::format("mesh{}", m);
				if (primitive.type != cgltf_primitive_type_triangles) {
					CATALYST_CORE_WARN("glTF: '{0}' primitive {1} üçgen listesi değil; atlanıyor.", meshName, p);
					continue;
				}
				if (primitive.has_draco_mesh_compression) {
					CATALYST_CORE_WARN("glTF: '{0}' Draco sıkıştırması kullanıyor (desteklenmiyor); atlanıyor.", meshName);
					continue;
				}
				MeshData part;
				std::string warning;
				if (!readPrimitive(primitive, part, warning)) {
					CATALYST_CORE_WARN("glTF: '{0}' primitive {1} okunamadı: {2}", meshName, p, warning);
					continue;
				}
				Submesh submesh;
				submesh.firstIndex = static_cast<uint32_t>(mesh.indices.size());
				submesh.indexCount = static_cast<uint32_t>(part.indices.size());
				if (primitive.material) {
					submesh.materialIndex = static_cast<uint32_t>(cgltf_material_index(data, primitive.material));
				}
				else {
					submesh.materialIndex = defaultMaterial;
					usesDefaultMaterial = true;
				}
				const auto baseVertex = static_cast<uint32_t>(mesh.vertices.size());
				mesh.vertices.insert(mesh.vertices.end(), part.vertices.begin(), part.vertices.end());
				for (uint32_t index : part.indices)
					mesh.indices.push_back(baseVertex + index);
				mesh.submeshes.push_back(submesh);
			}
			mesh.computeBounds();
			model.meshes.push_back(std::move(mesh));
			model.meshNames.push_back(source.name ? source.name : std::format("Mesh {}", m));
		}
	}
	if (usesDefaultMaterial || model.materials.empty())
		model.materials.push_back({ .name = "Default" });

	// Örnekler: varsayılan sahnenin node ağacı (sahne yoksa kökteki bütün node'lar)
	const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
	if (scene) {
		for (cgltf_size i = 0; i < scene->nodes_count; ++i)
			collectInstances(data, scene->nodes[i], model);
	}
	else {
		for (cgltf_size i = 0; i < data->nodes_count; ++i)
			if (!data->nodes[i].parent)
				collectInstances(data, &data->nodes[i], model);
	}
	for (const ModelInstance& instance : model.instances)
		model.bounds.expand(model.meshes[instance.meshIndex].bounds.transformed(instance.transform));

	return model;
}
