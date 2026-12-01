#pragma once
#include "Core/Base.h"
#include "Catalyst/Scene/Entity.h"

#include <yaml-cpp/yaml.h>

#include <string>
#include <unordered_map>
#include <vector>

// Sahne dosyası okuyucu/yazıcısının motor içinde paylaşılan parçaları (prefab örnekleri: Scene/Prefab.cpp). Oyun kodu ve
// editör bunları değil SceneSerializer'ı kullanır.
namespace Catalyst::SceneSerializerInternal {
	struct ReadOptions {
		bool overrideRootParent = false;	// kökler (parent'ı listede olmayanlar) rootParent'ın çocuğu olur
		Entity rootParent;
		bool newIds = false;				// her entity yeni kimlik alır; liste içindeki referanslar yeni kimliklere bağlanır
	};

	// Tek bir entity'nin düz kaydı (id, name, tag, active, layer, parent, components, behaviours). prefabMarker: örneğin
	// parçasıysa "_prefab" işareti de (yapıştırma/geri alma metni; sahne dosyasında örnekler ayrıca yazılır).
	YAML::Node writeEntityNode(const Scene& scene, Entity entity, bool prefabMarker);
	// root ve alt ağacının düz kayıtları (hiyerarşi sırasıyla), prefab örnekleri açık, işaretsiz.
	YAML::Node writeSubtreeNodes(const Scene& scene, Entity root);
	// Düğümdeki (ve altındaki) map'te geçen kimlik metinlerini yenileriyle değiştirir (id, parent, Entity referansları).
	void remapIds(YAML::Node node, const std::unordered_map<std::string, std::string>& map);
	// Entity listesini sahneye kurar (prefab örnek kayıtları açılır). Eklenen kökler ve bütün entity'ler (sırayla).
	bool readEntityList(Scene& scene, const YAML::Node& list, const ReadOptions& options, std::vector<Entity>* roots, std::vector<Entity>* created);
	// Var olan bir entity'nin bileşenlerini ve Behaviour'larını kayda göre yerinde günceller: kayıtta olmayan bileşenler
	// (Transform dışında) silinir, olanlar eklenir ve alanları okunur; Behaviour'lar aynı tiplerse alanları okunur, değilse
	// yeniden kurulur.
	void applyEntityData(Scene& scene, Entity entity, const YAML::Node& node);
}
