#pragma once
#include "Catalyst/Asset.h"
#include "Catalyst/Export.h"
#include "Catalyst/Math/Color.h"
#include "Catalyst/Math/Quaternion.h"
#include "Catalyst/Math/Vector3.h"
#include "Catalyst/Scene/Entity.h"
#include "Catalyst/UUID.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Catalyst {
	struct SceneData;

	// Sahnenin ortam ışığı: hiçbir ışığın doğrudan görmediği yüzeyler de bu kadar aydınlanır (Unity: Environment Lighting).
	struct Environment {
		Color ambientColor{ 0.42f, 0.46f, 0.52f };
		float ambientIntensity = 0.35f;
	};

	// Entity'lerden oluşan bir dünya. Motor sahnedeki her şeyi kendisi günceller ve çizer: çizmek için bir entity'ye
	// MeshRenderer, aydınlatmak için Light, görmek için Camera eklemek yeterli.
	class CATALYST_API Scene {
	public:
		explicit Scene(std::string_view name = "Scene");
		~Scene();
		Scene(const Scene&) = delete;
		Scene& operator=(const Scene&) = delete;

		const std::string& getName() const;
		void setName(std::string_view name);

		// Yeni entity (Transform'u orijinde). parent verilirse onun çocuğu olarak.
		Entity createEntity(std::string_view name = "Entity");
		Entity createEntity(std::string_view name, Entity parent);
		// Hazır bir şekil: MeshRenderer'lı (varsayılan materyalli) yeni entity (Unity: GameObject.CreatePrimitive).
		Entity createPrimitive(PrimitiveType type, Entity parent = {});
		// Entity'yi bütün çocuklarıyla siler. Oyun kodu çalışırken çağrılırsa frame'in sonunda silinir
		// (Unity'deki Destroy gibi); o ana kadar entity geçerli kalır.
		void destroy(Entity entity);
		// Entity'nin bütün bileşenleri ve çocuklarıyla bir kopyasını oluşturur (Unity: Instantiate).
		// Kopya, original ile aynı parent'ın altına konur.
		Entity instantiate(Entity original);
		// Prefab'ın bir örneğini oluşturur (Unity: Instantiate(prefab)). Prefab'daki konumunda ya da verilen konum ve
		// dönüşle; parent verilirse onun çocuğu olarak (konum parent'a göre). Prefab bulunamazsa geçersiz entity.
		Entity instantiate(const Prefab& prefab, Entity parent = {});
		Entity instantiate(const Prefab& prefab, const Vector3& position, const Quaternion& rotation = Quaternion::identity, Entity parent = {});

		// İsmi verilen ilk entity (yoksa geçersiz entity). Unity: GameObject.Find.
		Entity findByName(std::string_view name) const;
		Entity findByID(UUID id) const;
		// T bileşenini (ya da Behaviour'unu) taşıyan bütün entity'ler. Unity: FindObjectsOfType.
		template<typename T>
		std::vector<Entity> findEntitiesWith() const;

		// Parent'ı olmayan entity'ler (hiyerarşinin kökleri), oluşturulma sırasıyla.
		std::vector<Entity> getRootEntities() const;
		size_t getEntityCount() const;

		Environment& getEnvironment();
		const Environment& getEnvironment() const;
	private:
		friend class Entity;
		friend class SceneHost;
		friend class Transform;

		std::vector<Entity> findEntitiesWithBuiltin(Detail::ComponentId id) const;
		std::vector<Entity> getEntitiesWithBehaviours() const;

		std::unique_ptr<SceneData> m_data;
	};

	template<typename T>
	std::vector<Entity> Scene::findEntitiesWith() const {
		if constexpr (std::is_base_of_v<Behaviour, T>) {
			std::vector<Entity> result;
			for (Entity entity : getEntitiesWithBehaviours()) {
				if (entity.getComponent<T>())
					result.push_back(entity);
			}
			return result;
		}
		else {
			return findEntitiesWithBuiltin(Detail::ComponentIdOf<T>::value);
		}
	}
}
