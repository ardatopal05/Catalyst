#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Scene/Entity.h"

#include <vector>

namespace Catalyst {
	// Kemiklere bağlı (skin'li) bir mesh'i çizer: köşeler kemik nesnelerinin hareketiyle şekil değiştirir (karakterler).
	// Skin'li bir model sahneye eklenince kendiliğinden kurulur. Kemik nesnelerini bir Animator ya da script'ler hareket ettirir;
	// nesnenin kendi Transform'u çizimi etkilemez (mesh kemiklerin olduğu yerde çizilir).
	struct SkinnedMeshRenderer {
		Mesh mesh;
		std::vector<Material> materials;	// alt mesh başına bir materyal (MeshRenderer gibi)
		std::vector<Entity> bones;			// mesh'in eklem sırasıyla kemik nesneleri
		bool enabled = true;
		bool castShadows = true;			// ışıkların önündeyse gölge düşürür
	};

	template<>
	struct Detail::ComponentIdOf<SkinnedMeshRenderer> {
		static constexpr ComponentId value = ComponentId::SkinnedMeshRenderer;
	};
}
