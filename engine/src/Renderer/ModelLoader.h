#pragma once
#include "Core/Base.h"
#include "Animation/AnimationClipData.h"
#include "Renderer/Image.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/GpuMesh.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst {
	// glTF'in PBR materyal verisi (Lit materyaline birebir aktarılır). Texture alanları ModelData::images içindeki
	// indekstir (-1: yok).
	struct ModelMaterial {
		std::string name;
		glm::vec4 baseColorFactor{ 1.0f };	// linear
		glm::vec3 emissiveFactor{ 0.0f };	// linear
		float emissiveStrength = 1.0f;		// KHR_materials_emissive_strength
		float metallicFactor = 1.0f;
		float roughnessFactor = 1.0f;
		float normalScale = 1.0f;
		float occlusionStrength = 1.0f;
		AlphaMode alphaMode = AlphaMode::Opaque;
		float alphaCutoff = 0.5f;
		bool doubleSided = false;
		int baseColorImage = -1;			// sRGB
		int normalImage = -1;				// linear
		int emissiveImage = -1;				// sRGB
		int metallicRoughnessImage = -1;	// linear
		int occlusionImage = -1;			// linear
	};

	// Sahnedeki bir mesh örneği (glTF node'u): hangi mesh, hangi dünya matrisiyle.
	struct ModelInstance {
		uint32_t meshIndex = 0;
		glm::mat4 transform{ 1.0f };
		std::string name;
	};

	// glTF node'u: modelin hiyerarşisindeki bir nesne (sahneye eklenince her biri bir entity olur). Yerel dönüşüm.
	struct ModelNode {
		std::string name;			// kardeşleri arasında tekil: animasyonlar nesneleri bu adlardan oluşan yolla bulur
		int32_t parent = -1;		// nodes'ta kendisinden önce gelir; -1: modelin kökünde
		glm::vec3 translation{ 0.0f };
		glm::vec4 rotation{ 0.0f, 0.0f, 0.0f, 1.0f };	// quaternion (x, y, z, w)
		glm::vec3 scale{ 1.0f };
		int32_t mesh = -1;
		int32_t skin = -1;
	};

	// glTF skin'i: mesh'in eklem sırasıyla eklem node'ları (nodes'taki numaraları).
	struct ModelSkin {
		std::string name;
		std::vector<uint32_t> joints;
	};

	// Bir modelin CPU'daki hali. Faz 6'da asset importer'ı bunu üretip diske (Library/) yazacak.
	struct CATALYST_API ModelData {
		std::vector<MeshData> meshes;
		std::vector<std::string> meshNames;
		std::vector<ModelMaterial> materials;	// en az bir tane (glTF'te materyal yoksa varsayılan)
		std::vector<Image> images;				// çözülmüş görüntüler (boş olanlar yüklenemeyenler)
		std::vector<std::string> imageNames;
		std::vector<std::vector<std::byte>> encodedImages;	// dosyadaki (PNG/JPG) hali; import önbelleğine yazılır
		std::vector<ModelInstance> instances;
		AABB bounds;							// bütün örneklerin dünya uzayındaki sınırları
		std::vector<ModelNode> nodes;			// varsayılan sahnenin node'ları, önce-ebeveyn sırasıyla
		std::vector<ModelSkin> skins;
		std::vector<AnimationClipData> animations;	// kanal yolları modelin köküne göre (ModelNode::name'lerden)
	};

	// glTF 2.0 (.gltf + harici/gömülü buffer'lar, .glb) yükleyici (cgltf): mesh'ler, materyaller, node hiyerarşisi, skin'ler
	// (köşe başına 4 eklem) ve animasyonlar (öteleme, dönüş, ölçek; step, linear, cubic spline). Desteklenmeyenler (morph
	// target, kamera/ışık node'ları) atlanır. Başarısızsa nullopt döner ve error doldurulur.
	class CATALYST_API ModelLoader {
	public:
		static std::optional<ModelData> loadGLTF(const std::filesystem::path& path, std::string* error = nullptr);
	};
}
