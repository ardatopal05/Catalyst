#pragma once
#include "Renderer/GpuMesh.h"

#include <glm/glm.hpp>

namespace Catalyst {
	// Bir viewProjection'ın görüş hacmi (standart derinlik 0..1): ax + by + cz + d >= 0 içeride. Kamera ve gölge
	// haritalarının nesne elemesinde.
	struct Frustum {
		glm::vec4 planes[6];

		explicit Frustum(const glm::mat4& m) {
			const glm::vec4 row0(m[0][0], m[1][0], m[2][0], m[3][0]);
			const glm::vec4 row1(m[0][1], m[1][1], m[2][1], m[3][1]);
			const glm::vec4 row2(m[0][2], m[1][2], m[2][2], m[3][2]);
			const glm::vec4 row3(m[0][3], m[1][3], m[2][3], m[3][3]);
			planes[0] = row3 + row0;	// sol
			planes[1] = row3 - row0;	// sağ
			planes[2] = row3 + row1;	// alt
			planes[3] = row3 - row1;	// üst
			planes[4] = row2;			// yakın (z >= 0)
			planes[5] = row3 - row2;	// uzak (z <= w)
		}

		bool intersects(const AABB& box) const {
			for (const glm::vec4& plane : planes) {
				// Kutunun düzlemin normali yönündeki en uzak köşesi bile dışarıdaysa kutu tamamen dışarıda.
				const glm::vec3 positive(plane.x >= 0.0f ? box.max.x : box.min.x, plane.y >= 0.0f ? box.max.y : box.min.y,
					plane.z >= 0.0f ? box.max.z : box.min.z);
				if (glm::dot(glm::vec3(plane), positive) + plane.w < 0.0f)
					return false;
			}
			return true;
		}
	};
}
