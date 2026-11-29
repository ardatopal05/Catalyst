#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Timestep.h"
#include "Scene/SceneData.h"

#include <memory>

namespace Catalyst {
	// Sahneyi çalıştıranların (sandbox, ileride editör ve oyun player'ı) ve motorun sistemlerinin (SceneRenderer,
	// Model) kullandığı arayüz. Oyun kodu bunları görmez; kullanıcı başlıklarında yalnızca script'lerin ihtiyacı var.
	//
	// Edit / Play (roadmap ilke 6): düzenlenen sahne updateEditor ile güncellenir (script yok); Play'de sahnenin
	// copy() ile alınmış bir kopyası updateRuntime ile çalışır, Stop'ta kopya atılır.
	class CATALYST_API SceneHost {
	public:
		static SceneData& getData(Scene& scene) { return *scene.m_data; }
		static const SceneData& getData(const Scene& scene) { return *scene.m_data; }
		static entt::registry& getRegistry(Scene& scene) { return scene.m_data->registry; }
		static const entt::registry& getRegistry(const Scene& scene) { return scene.m_data->registry; }

		static Entity makeEntity(const Scene& scene, entt::entity handle) {
			return Entity(const_cast<Scene*>(&scene), static_cast<uint32_t>(handle));
		}
		static entt::entity getHandle(Entity entity) { return static_cast<entt::entity>(entity.m_handle); }
		// Sahnedeki bir Transform'u / Behaviour'u sahibine bağlar (yalnızca sahne oluştururken ve kopyalarken).
		static void bindTransform(Transform& transform, Scene& scene, entt::entity entity);
		static void bindBehaviour(Behaviour& behaviour, Scene& scene, entt::entity entity);

		// Bütün entity'leri, bileşenleri, hiyerarşiyi ve UUID'leri koruyarak bağımsız bir kopya. Behaviour'lar
		// kopyalanır (alanlarıyla) ama kopyada henüz hiçbiri başlamamıştır.
		static std::unique_ptr<Scene> copy(const Scene& source);

		// Oyunun başlaması: bütün Behaviour'ların onCreate'i. updateRuntime ilk çağrıldığında kendiliğinden yapılır.
		static void startRuntime(Scene& scene);
		// Oyunun durması: başlamış Behaviour'ların onDestroy'u.
		static void stopRuntime(Scene& scene);
		static bool isRunning(const Scene& scene) { return scene.m_data->running; }

		// Play: script'ler (onStart, onUpdate) -> ertelenen silmeler -> transform'lar.
		static void updateRuntime(Scene& scene, Timestep ts);
		// Edit: yalnızca transform'lar (script ve fizik çalışmaz).
		static void updateEditor(Scene& scene, Timestep ts);
		// Dünya matrislerini günceller (değişen yoksa ucuz). SceneRenderer çizmeden önce çağırır.
		static void updateTransforms(Scene& scene);

		// Oyun görüntüsünü çizen kamera: aktif ve primary olan ilk kamera, yoksa aktif ilk kamera (eklenme sırasıyla).
		static Entity findMainCamera(const Scene& scene);

		// Ertelenmiş entity silmelerini ve Behaviour kaldırmalarını yapar (onDestroy'larıyla).
		static void processPending(SceneData& data);
	};
}
