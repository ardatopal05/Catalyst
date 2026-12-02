#pragma once
#include "Core/Base.h"
#include "RHI/RHITypes.h"

#include <glm/glm.hpp>

#include <cfloat>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }

	// Standart vertex formatı (roadmap 3.4). UV'ler glTF/D3D düzeninde: v = 0 görüntünün üstü.
	// tangent.w, bitangent'ın yönüdür: B = cross(N, T.xyz) * T.w (glTF ile aynı).
	struct Vertex {
		glm::vec3 position{ 0.0f };
		glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
		glm::vec2 uv{ 0.0f };
		glm::vec4 tangent{ 1.0f, 0.0f, 0.0f, 1.0f };
	};
	static_assert(sizeof(Vertex) == 48);

	// Skin'li (kemiklere bağlı) mesh'lerde köşe başına en çok 4 eklem ve ağırlıkları (toplamı 1). Eklem numaraları mesh'in
	// eklem listesine (SkinnedMeshRenderer::bones ve MeshData::inverseBindMatrices sırası) göredir. Ayrı bir vertex buffer'da.
	struct SkinVertex {
		glm::uvec4 joints{ 0u };
		glm::vec4 weights{ 1.0f, 0.0f, 0.0f, 0.0f };
	};
	static_assert(sizeof(SkinVertex) == 32);

	// Mesh'in tek materyalle çizilen parçası (glTF'te bir "primitive").
	struct Submesh {
		uint32_t firstIndex = 0;
		uint32_t indexCount = 0;
		uint32_t materialIndex = 0;	// modelin materyal listesindeki yuva
	};

	struct CATALYST_API AABB {
		glm::vec3 min{ FLT_MAX };
		glm::vec3 max{ -FLT_MAX };

		bool isValid() const { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }
		void expand(const glm::vec3& point) { min = glm::min(min, point); max = glm::max(max, point); }
		void expand(const AABB& other) { if (other.isValid()) { expand(other.min); expand(other.max); } }
		glm::vec3 getCenter() const { return (min + max) * 0.5f; }
		glm::vec3 getExtents() const { return (max - min) * 0.5f; }
		// Dönüştürülmüş kutuyu saran eksen hizalı kutu.
		AABB transformed(const glm::mat4& matrix) const;
	};

	// CPU'daki mesh verisi (yükleyiciler ve primitive üreticileri bunu döner; GPU'ya GpuMesh::create ile çıkar).
	struct CATALYST_API MeshData {
		std::vector<Vertex> vertices;
		std::vector<uint32_t> indices;	// üçgen listesi, saat yönünün tersi ön yüz
		std::vector<Submesh> submeshes;
		AABB bounds;
		// Skin: köşe başına eklem ağırlıkları (boş ya da vertices kadar) ve eklemlerin ters bağlama matrisleri (bağlama
		// anındaki dünya matrislerinin tersi; eklem başına bir tane).
		std::vector<SkinVertex> skin;
		std::vector<glm::mat4> inverseBindMatrices;

		bool isSkinned() const { return !skin.empty() && skin.size() == vertices.size() && !inverseBindMatrices.empty(); }
		void computeBounds();
		// Tangent'ları MikkTSpace ile üretir (glTF'in tangent'sız modeller için önerdiği yöntem). Normal ve UV gerekir.
		bool generateTangents();
		// Düz (flat) normaller: köşeler üçgen başına ayrılır (glTF: normali olmayan modeller).
		void generateFlatNormals();
	};

	// Fiziğin kullandığı CPU kopyası (MeshCollider): yalnızca konumlar ve üçgenler. Asset yöneticisi mesh'le birlikte tutar
	// (Unity'deki "Read/Write" açık mesh gibi); paylaşılır, değişmez (mesh yeniden yüklenince yenisi gelir).
	struct CATALYST_API CollisionMesh {
		std::vector<glm::vec3> positions;
		std::vector<uint32_t> indices;	// üçgen listesi

		static std::shared_ptr<const CollisionMesh> fromMeshData(const MeshData& data);
	};

	// Skin'li mesh'in eklem verisi (CPU; renderer ve testler kullanır). Paylaşılır, değişmez.
	struct CATALYST_API MeshSkin {
		std::vector<glm::mat4> inverseBindMatrices;

		uint32_t getJointCount() const { return static_cast<uint32_t>(inverseBindMatrices.size()); }
		// Skin'li değilse nullptr.
		static std::shared_ptr<const MeshSkin> fromMeshData(const MeshData& data);
	};

	// Built-in primitive'ler (editörde "Create -> 3D Object" menüsü; Faz 6'da sabit UUID'li built-in asset'ler).
	// Hepsi orijinde, Y yukarı, dışa bakan normaller, tangent'lı.
	namespace Primitives {
		CATALYST_API MeshData triangle();									// XY düzleminde, +Z'ye bakar
		CATALYST_API MeshData quad();										// XY düzleminde 1x1, +Z'ye bakar
		CATALYST_API MeshData cube();										// 1x1x1
		CATALYST_API MeshData plane(float size = 10.0f, uint32_t subdivisions = 1, float uvTiling = 1.0f);	// XZ, +Y'ye bakar
		CATALYST_API MeshData sphere(float radius = 0.5f, uint32_t segments = 32, uint32_t rings = 16);
		CATALYST_API MeshData capsule(float radius = 0.5f, float height = 2.0f, uint32_t segments = 32, uint32_t hemisphereRings = 8);	// Y ekseni boyunca
	}

	// GPU'daki mesh: tek vertex/index buffer + submesh listesi. Faz 6'da mesh asset'leri.
	// recreatePolicy: primitive'ler gibi küçük mesh'ler RetainInitialData (cihaz yeniden kurulunca kendiliğinden gelir);
	// dosyadan gelen büyük mesh'ler OwnerReuploads (sahibi yeniden yükler, bkz. EditorAssetManager::onDeviceRecreated).
	struct CATALYST_API GpuMesh {
		RHI::BufferHandle vertexBuffer;
		RHI::BufferHandle indexBuffer;
		RHI::BufferHandle skinBuffer;			// skin'li mesh'lerde: SkinVertex'ler (vertex buffer slot 1)
		std::shared_ptr<const MeshSkin> skin;	// skin'li mesh'lerde: eklemler
		uint32_t vertexCount = 0;
		uint32_t indexCount = 0;
		RHI::IndexType indexType = RHI::IndexType::U32;
		std::vector<Submesh> submeshes;
		AABB bounds;

		bool isValid() const { return vertexBuffer.isValid() && indexBuffer.isValid(); }

		bool isSkinned() const { return skinBuffer.isValid() && skin != nullptr; }

		// Standart vertex formatının düzeni (POSITION, NORMAL, TEXCOORD0, TANGENT).
		static const RHI::VertexLayout& getVertexLayout();
		// Skin buffer'ının düzeni (BLENDINDICES, BLENDWEIGHT): skin'li çizimlerde slot 1.
		static const RHI::VertexLayout& getSkinVertexLayout();
		static GpuMesh create(RHI::Device& device, const MeshData& data, const std::string& name,
			RHI::RecreatePolicy recreatePolicy = RHI::RecreatePolicy::RetainInitialData);
		// Aynı boyuttaki veriyi yeniden yükler (OwnerReuploads). Boyut farklıysa false.
		bool upload(RHI::Device& device, const MeshData& data) const;

		void destroy(RHI::Device& device);
	};
}
