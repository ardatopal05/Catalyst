#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Timestep.h"
#include "Scene/SceneData.h"

#include <memory>

namespace Catalyst {
	class AudioWorld;
	class PhysicsWorld;
	struct PhysicsEvent;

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

		// Kimliği verilen entity (sahne dosyası yüklenirken). Kimlik sahnede varsa geçersiz entity döner.
		static Entity createEntity(Scene& scene, UUID id, std::string_view name, Entity parent);
		// Kardeşler arasındaki sıra (köklerde sahnenin kök listesi; Hierarchy'de görünen sıra). Editör: sürükle-bırak ile
		// sıralama, silme ya da taşıma geri alınınca entity'yi eski yerine koyma. Fazla büyük index sona koyar.
		static size_t getSiblingIndex(Entity entity);
		static void setSiblingIndex(Entity entity, size_t index);

		// Tipi isimle bilinen bir Behaviour ekler (sahne dosyası, editör). Oyun çalışıyorsa onCreate çağrılır.
		static Behaviour& addBehaviour(Entity entity, const Detail::BehaviourType& type) { return entity.addBehaviour(type); }
		// Entity'nin Behaviour'ları eklenme sırasıyla (editör: Inspector, undo). Kaldırılmayı bekleyenler nullptr.
		static size_t getBehaviourCount(Entity entity) { return entity.getBehaviourCount(); }
		static Behaviour* getBehaviour(Entity entity, size_t index) { return entity.getBehaviour(index); }
		static const Detail::BehaviourType* getBehaviourType(Entity entity, size_t index);
		static void removeBehaviour(Entity entity, size_t index);
		// Behaviour'un sırasını değiştirir (Inspector'da sürükleme, kaldırmayı geri alma).
		static void moveBehaviour(Entity entity, size_t from, size_t to);

		// Bütün entity'leri, bileşenleri, hiyerarşiyi ve UUID'leri koruyarak bağımsız bir kopya. Behaviour'lar
		// kopyalanır (alanlarıyla) ama kopyada henüz hiçbiri başlamamıştır.
		static std::unique_ptr<Scene> copy(const Scene& source);

		// Oyunun başlaması: bütün Behaviour'ların onCreate'i. updateRuntime ilk çağrıldığında kendiliğinden yapılır.
		static void startRuntime(Scene& scene);
		// Oyunun durması: başlamış Behaviour'ların onDestroy'u.
		static void stopRuntime(Scene& scene);
		static bool isRunning(const Scene& scene) { return scene.m_data->running; }

		// Play: onStart'lar -> sabit adımlar (her birinde onFixedUpdate, fizik) -> fiziğin Transform'ları (yumuşatılmış)
		// -> onUpdate'ler -> ertelenen silmeler -> animasyonlar -> transform'lar -> ses.
		static void updateRuntime(Scene& scene, Timestep ts);
		// Editörde Simulate: yalnızca fizik (script'ler çalışmaz). Stop'ta stopRuntime.
		static void updateSimulation(Scene& scene, Timestep ts);
		// Sahnenin fizik dünyası (çalışmıyorsa nullptr).
		static PhysicsWorld* getPhysics(Scene& scene);
		// Sahnenin ses dünyası (Play'de; çalışmıyorsa ve Simulate'te nullptr).
		static AudioWorld* getAudio(Scene& scene);
		// Edit: yalnızca transform'lar (script ve fizik çalışmaz).
		static void updateEditor(Scene& scene, Timestep ts);
		// Dünya matrislerini günceller (değişen yoksa ucuz). SceneRenderer çizmeden önce çağırır.
		static void updateTransforms(Scene& scene);

		// Oyun görüntüsünü çizen kamera: aktif ve primary olan ilk kamera, yoksa aktif ilk kamera (eklenme sırasıyla).
		static Entity findMainCamera(const Scene& scene);

		// Ertelenmiş entity silmelerini ve Behaviour kaldırmalarını yapar (onDestroy'larıyla).
		static void processPending(SceneData& data);
	private:
		// Sabit adımlar: onFixedUpdate'ler (scripted: script'i olan entity'ler; Simulate'te boş) ve fizik; sonra fiziğin
		// Transform'ları.
		static void stepPhysics(Scene& scene, Timestep ts, const std::vector<entt::entity>& scripted);
		// Bir adımın temas olayları: iki tarafın başlamış ve etkin Behaviour'larına (onCollision*/onTrigger*).
		static void dispatchPhysicsEvents(Scene& scene, const std::vector<PhysicsEvent>& events);
	};
}
