#pragma once
#include "Catalyst/Scene/Entity.h"

#include <vector>

namespace Catalyst {
	struct Mesh;
	class Material;

	// Entity'yi bir model/şekil olarak çizer: hangi mesh, hangi materyallerle. Çizim için başka bir şey gerekmez;
	// sahnedeki her aktif MeshRenderer motor tarafından çizilir.
	// (Faz 6'ya kadar mesh ve materyaller motorun/host'un oluşturduğu nesnelerdir; Faz 6'da asset'ler.)
	struct MeshRenderer {
		const Mesh* mesh = nullptr;
		// Mesh'in her parçası (submesh) için bir materyal; eksikse ilki, hiç yoksa varsayılan beyaz materyal.
		std::vector<const Material*> materials;
		bool enabled = true;
	};

	template<>
	struct Detail::ComponentIdOf<MeshRenderer> {
		static constexpr ComponentId value = ComponentId::MeshRenderer;
	};
}
