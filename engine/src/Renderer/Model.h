#pragma once
#include "Core/Base.h"
#include "Renderer/Material.h"
#include "Renderer/Mesh.h"
#include "Renderer/ModelLoader.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	class SceneRenderer;

	// GPU'daki bir model: mesh'ler, materyaller, texture'lar ve mesh örnekleri (glTF node'ları).
	// Geçici yapı: Faz 5'te örnekler entity'lere, Faz 6'da mesh/materyal/texture'lar asset'lere ayrılır.
	class CATALYST_API Model {
	public:
		// glTF dosyasını (sanal yol olabilir) yükler ve GPU kaynaklarını oluşturur. Başarısızsa false (error doldurulur).
		bool load(RHI::Device& device, const MaterialDefaults& defaults, std::string_view path, std::string* error = nullptr);
		// CPU verisinden oluşturur (yükleyici ya da testler için).
		void create(RHI::Device& device, const MaterialDefaults& defaults, const ModelData& data, const std::string& name);
		void destroy(RHI::Device& device);

		// Cihaz yeniden oluşturulduğunda (GraphicsDeviceRecreatedEvent) çağrılır: mesh ve texture'lar büyük olduğu için
		// CPU kopyaları tutulmaz (OwnerReuploads); dosya yeniden okunup GPU'ya yüklenir. Faz 6'da asset sisteminin işi.
		bool reupload(RHI::Device& device);

		bool isValid() const { return !m_meshes.empty(); }
		// Bütün örnekleri, verilen dünya matrisiyle çarpılmış halde çizer.
		void draw(SceneRenderer& renderer, const glm::mat4& transform = glm::mat4(1.0f)) const;

		const std::string& getName() const { return m_name; }
		const AABB& getBounds() const { return m_bounds; }	// model uzayında
		const std::vector<Mesh>& getMeshes() const { return m_meshes; }
		const std::vector<ModelInstance>& getInstances() const { return m_instances; }
		std::vector<Material>& getMaterials() { return m_materials; }
		uint32_t getTriangleCount() const;
		size_t getTextureCount() const { return m_textures.size(); }
	private:
		struct TextureSource {
			int image = -1;
			RHI::TextureHandle texture;
		};

		std::string m_name;
		std::filesystem::path m_sourcePath;			// reupload için (create ile oluşturulduysa boş)
		std::vector<TextureSource> m_textureSources;
		std::vector<Mesh> m_meshes;
		std::vector<Material> m_materials;
		std::vector<RHI::TextureHandle> m_textures;
		std::vector<ModelInstance> m_instances;
		AABB m_bounds;
	};
}
