#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Scene/Entity.h"

#include <vector>

namespace Catalyst {
	// Entity'yi bir şekil olarak çizer: hangi mesh, hangi materyallerle. Çizim için başka bir şey gerekmez; sahnedeki
	// her aktif MeshRenderer motor tarafından çizilir.
	//
	//   MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
	//   renderer.mesh = Mesh::primitive(PrimitiveType::Sphere);
	//   renderer.materials = { Material::load("materials/Kirmizi.cmat") };
	// (Hazır şekiller için kısa yol: scene.createPrimitive(PrimitiveType::Sphere).)
	struct MeshRenderer {
		Mesh mesh;
		// Mesh'in her parçası (submesh) için bir materyal; eksikse ilki, hiç yoksa varsayılan beyaz materyal.
		std::vector<Material> materials;
		bool enabled = true;
		bool castShadows = true;	// ışıkların önündeyse gölge düşürür
	};

	template<>
	struct Detail::ComponentIdOf<MeshRenderer> {
		static constexpr ComponentId value = ComponentId::MeshRenderer;
	};
}
