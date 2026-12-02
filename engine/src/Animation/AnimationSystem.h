#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Animator.h"
#include "Catalyst/Scene/SkinnedMeshRenderer.h"

#include <glm/glm.hpp>

#include <vector>

namespace Catalyst {
	class Scene;
	struct MeshSkin;

	// Animator'ları oynatan sistem (roadmap 9.5) ve skin'li mesh'lerin eklem matrisleri.
	//
	//   - Oyun çalışırken her frame (SceneHost::updateRuntime, onUpdate'lerden sonra, dünya dönüşümlerinden önce) etkin
	//     Animator'ların zamanı ilerler, klipler örneklenip hedef nesnelerin yerel Transform'larına yazılır.
	//   - Kanal hedefleri Animator'ın nesnesine göre ad yollarıyla bulunur (hiyerarşi değişince yeniden).
	//   - Geçişte (fade) önce sönen klip yazılır, sonra yeni klip ağırlığıyla karıştırılır: yeni klibin dokunmadığı değerler
	//     sönen klipte kalır, sönen klibin dokunmadıkları nesnenin o anki değerinden yeni klibe geçer.
	//   - playOnStart: Animator etkin görüldüğünde (oyun başında onCreate'lerden sonra, onStart'lardan önce; sonradan oluşan
	//     ya da etkinleşen nesnede frame sonunda) ilk klip döngüde başlar; o arada play/stop çağrıldıysa uygulanmaz.
	//   - Klibin modeli yükleniyorsa o Animator bekler (zaman ilerlemez).
	class CATALYST_API AnimationSystem {
	public:
		static void update(Scene& scene, float deltaTime);

		// Skin'li mesh'in eklem matrisleri (dünya uzayında): kemiğin dünya matrisi x ters bağlama matrisi. Kemiği olmayan
		// ya da başka sahnedeki eklemler için fallback (genelde nesnenin kendi dünya matrisi: mesh bağlama duruşunda çizilir).
		// Sahnenin dünya matrisleri güncel olmalı.
		static void computeSkinMatrices(const Scene& scene, const SkinnedMeshRenderer& renderer, const MeshSkin& skin, const glm::mat4& fallback,
			std::vector<glm::mat4>& out);
	private:
		static Detail::AnimatorLink& getLink(Animator& animator) { return animator.m_link; }
		friend struct Animator;
	};
}
