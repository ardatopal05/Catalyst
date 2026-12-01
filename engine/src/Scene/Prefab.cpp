#include "Scene/Prefab.h"
#include "Asset/AssetManager.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/Transform.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Scene/SceneData.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializer.h"
#include "Serialization/SceneSerializerInternal.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <unordered_set>

using namespace Catalyst;
using namespace Catalyst::SceneSerializerInternal;

namespace {
	// --- Türetilen kimlikler: SplitMix64'ün karıştırması ve tersi (ikisi de birebir) ---

	constexpr uint64_t mix(uint64_t z) {
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return z ^ (z >> 31);
	}

	// Tek sayının 2^64'e göre tersi (Newton: her adımda doğru bit sayısı ikiye katlanır).
	constexpr uint64_t inverseOdd(uint64_t a) {
		uint64_t x = a;
		for (int i = 0; i < 5; ++i)
			x *= 2 - a * x;
		return x;
	}

	// y = z ^ (z >> shift) işleminin tersi.
	constexpr uint64_t unshift(uint64_t y, int shift) {
		uint64_t z = y;
		for (int i = shift; i < 64; i += shift)
			z = y ^ (z >> shift);
		return z;
	}

	constexpr uint64_t unmix(uint64_t z) {
		z = unshift(z, 31);
		z *= inverseOdd(0x94D049BB133111EBull);
		z = unshift(z, 27);
		z *= inverseOdd(0xBF58476D1CE4E5B9ull);
		return unshift(z, 30);
	}

	static_assert(unmix(mix(0x123456789ABCDEFull)) == 0x123456789ABCDEFull);
	static_assert(unmix(mix(1)) == 1);

	constexpr uint64_t Salt = 0x5F3759DF1EE7C0DEull;

	constexpr const char* MarkerKey = "_prefab";

	std::string idText(UUID id) {
		return Yaml::formatUUID(id);
	}

	UUID readId(const YAML::Node& node, const char* key) {
		UUID id = UUID::invalid();
		Yaml::readKey(node, key, id);
		return id;
	}

	bool isInstanceEntry(const YAML::Node& node) {
		return node.IsMap() && node["prefab"] && !node["components"];
	}

	// Ayrıştırılan prefab'lar (iç içe örnekler kendini içermesin).
	thread_local std::vector<UUID> t_parsing;

	const PrefabInstanceComponent* linkOf(Entity entity) {
		if (!entity)
			return nullptr;
		return SceneHost::getRegistry(*entity.getScene()).try_get<PrefabInstanceComponent>(SceneHost::getHandle(entity));
	}

	bool isMemberOf(Entity entity, UUID instance) {
		const PrefabInstanceComponent* link = linkOf(entity);
		return link && link->instance == instance;
	}

	bool same(const YAML::Node& a, const YAML::Node& b) {
		if (!a || !b)
			return !a && !b;
		return YAML::Dump(a) == YAML::Dump(b);
	}

	int layerOf(const YAML::Node& node) {
		int64_t layer = 0;
		Yaml::readKey(node, "layer", layer);
		return static_cast<int>(layer);
	}

	// --- Behaviour'lar: (tip, aynı tipteki sırası) ile eşlenir ---

	struct BehaviourSlot {
		std::string type;
		int occurrence = 0;
		YAML::Node node;
	};

	std::vector<BehaviourSlot> behaviourSlots(const YAML::Node& entity) {
		std::vector<BehaviourSlot> slots;
		const YAML::Node behaviours = entity["behaviours"];
		if (!behaviours || !behaviours.IsSequence())
			return slots;
		std::unordered_map<std::string, int> counts;
		for (const YAML::Node& script : behaviours) {
			std::string type;
			Yaml::readKey(script, "type", type);
			slots.push_back({ type, counts[type]++, script });
		}
		return slots;
	}

	// Override'ların bir entity'ye uygulanması (prefab'ın kaydı üzerinde).
	void applyEntityOverride(YAML::Node node, const YAML::Node& entry) {
		for (const char* key : { "name", "tag", "active", "layer" }) {
			if (entry[key])
				node[key] = YAML::Clone(entry[key]);
		}
		if (const YAML::Node components = entry["components"]; components && components.IsMap()) {
			if (!node["components"] || !node["components"].IsMap())
				node["components"] = YAML::Node(YAML::NodeType::Map);
			YAML::Node target = node["components"];
			for (const auto& component : components) {
				const std::string name = component.first.as<std::string>();
				if (!target[name] || !target[name].IsMap())
					target[name] = YAML::Node(YAML::NodeType::Map);
				YAML::Node fields = target[name];
				if (component.second.IsMap()) {
					for (const auto& field : component.second)
						fields[field.first.as<std::string>()] = YAML::Clone(field.second);
				}
			}
		}
		if (const YAML::Node removed = entry["removedComponents"]; removed && removed.IsSequence() && node["components"]) {
			YAML::Node target = node["components"];
			for (const YAML::Node& name : removed)
				target.remove(name.as<std::string>());
		}
		const YAML::Node behaviourOverrides = entry["behaviours"];
		const YAML::Node removedBehaviours = entry["removedBehaviours"];
		if (!behaviourOverrides && !removedBehaviours)
			return;
		std::vector<BehaviourSlot> slots = behaviourSlots(node);
		std::vector<bool> keep(slots.size(), true);
		const auto find = [&](const std::string& type, int occurrence) -> int {
			for (size_t i = 0; i < slots.size(); ++i) {
				if (slots[i].type == type && slots[i].occurrence == occurrence)
					return static_cast<int>(i);
			}
			return -1;
		};
		std::vector<YAML::Node> added;
		if (behaviourOverrides && behaviourOverrides.IsSequence()) {
			for (const YAML::Node& script : behaviourOverrides) {
				std::string type;
				int64_t index = 0;
				Yaml::readKey(script, "type", type);
				Yaml::readKey(script, "index", index);
				const int position = find(type, static_cast<int>(index));
				if (position < 0) {
					// Örneğe eklenmiş script: tam kaydı
					YAML::Node addedScript;
					addedScript["type"] = type;
					addedScript["enabled"] = script["enabled"] ? YAML::Clone(script["enabled"]) : YAML::Node(true);
					if (script["fields"])
						addedScript["fields"] = YAML::Clone(script["fields"]);
					added.push_back(addedScript);
					continue;
				}
				YAML::Node target = slots[position].node;
				if (script["enabled"])
					target["enabled"] = YAML::Clone(script["enabled"]);
				if (const YAML::Node fields = script["fields"]; fields && fields.IsMap()) {
					if (!target["fields"] || !target["fields"].IsMap())
						target["fields"] = YAML::Node(YAML::NodeType::Map);
					YAML::Node targetFields = target["fields"];
					for (const auto& field : fields)
						targetFields[field.first.as<std::string>()] = YAML::Clone(field.second);
				}
			}
		}
		if (removedBehaviours && removedBehaviours.IsSequence()) {
			for (const YAML::Node& script : removedBehaviours) {
				std::string type;
				int64_t index = 0;
				Yaml::readKey(script, "type", type);
				Yaml::readKey(script, "index", index);
				if (const int position = find(type, static_cast<int>(index)); position >= 0)
					keep[position] = false;
			}
		}
		YAML::Node list(YAML::NodeType::Sequence);
		for (size_t i = 0; i < slots.size(); ++i) {
			if (keep[i])
				list.push_back(slots[i].node);
		}
		for (const YAML::Node& script : added)
			list.push_back(script);
		if (list.size() > 0)
			node["behaviours"] = list;
		else
			node.remove("behaviours");
	}

	// Bir entity'nin prefab'dan farkı (override kaydı, "source" hariç) ve özellik adları (Inspector).
	struct EntityDiff {
		YAML::Node entry{ YAML::NodeType::Map };
		std::vector<std::string> properties;
	};

	EntityDiff diffEntity(const YAML::Node& actual, const YAML::Node& expected, bool isRoot) {
		EntityDiff diff;
		for (const char* key : { "name", "tag", "active" }) {
			if (!same(actual[key], expected[key])) {
				diff.entry[key] = YAML::Clone(actual[key]);
				diff.properties.emplace_back(key);
			}
		}
		if (layerOf(actual) != layerOf(expected)) {
			diff.entry["layer"] = layerOf(actual);
			diff.properties.emplace_back("layer");
		}

		const YAML::Node actualComponents = actual["components"];
		const YAML::Node expectedComponents = expected["components"];
		YAML::Node components(YAML::NodeType::Map);
		YAML::Node removedComponents(YAML::NodeType::Sequence);
		if (actualComponents && actualComponents.IsMap()) {
			for (const auto& component : actualComponents) {
				const std::string name = component.first.as<std::string>();
				const YAML::Node expectedFields = expectedComponents && expectedComponents.IsMap() ? expectedComponents[name] : YAML::Node();
				if (!expectedFields) {
					components[name] = YAML::Clone(component.second);	// örneğe eklenmiş bileşen: tam kaydı
					diff.properties.push_back("+" + name);
					continue;
				}
				if (!component.second.IsMap())
					continue;
				for (const auto& field : component.second) {
					const std::string fieldName = field.first.as<std::string>();
					if (same(field.second, expectedFields[fieldName]))
						continue;
					components[name][fieldName] = YAML::Clone(field.second);
					// Kökün yeri her zaman örneğindir: override sayılmaz (Inspector'da işaretlenmez).
					if (!(isRoot && name == "Transform" && (fieldName == "position" || fieldName == "rotation")))
						diff.properties.push_back(name + "." + fieldName);
				}
			}
		}
		if (expectedComponents && expectedComponents.IsMap()) {
			for (const auto& component : expectedComponents) {
				const std::string name = component.first.as<std::string>();
				if (!actualComponents || !actualComponents[name]) {
					removedComponents.push_back(name);
					diff.properties.push_back("-" + name);
				}
			}
		}
		// Kökün konumu ve dönüşü her zaman örneğindir (prefab'ın kökü taşınınca örnekler yerinde kalır).
		if (isRoot && actualComponents && actualComponents["Transform"]) {
			const YAML::Node transform = actualComponents["Transform"];
			for (const char* field : { "position", "rotation" }) {
				if (transform[field])
					components["Transform"][field] = YAML::Clone(transform[field]);
			}
		}
		if (components.size() > 0)
			diff.entry["components"] = components;
		if (removedComponents.size() > 0)
			diff.entry["removedComponents"] = removedComponents;

		// Script'ler
		const std::vector<BehaviourSlot> actualSlots = behaviourSlots(actual);
		const std::vector<BehaviourSlot> expectedSlots = behaviourSlots(expected);
		YAML::Node behaviours(YAML::NodeType::Sequence);
		YAML::Node removedBehaviours(YAML::NodeType::Sequence);
		const auto findIn = [](const std::vector<BehaviourSlot>& slots, const std::string& type, int occurrence) -> const BehaviourSlot* {
			for (const BehaviourSlot& slot : slots) {
				if (slot.type == type && slot.occurrence == occurrence)
					return &slot;
			}
			return nullptr;
		};
		for (const BehaviourSlot& slot : actualSlots) {
			const std::string label = std::format("{}#{}", slot.type, slot.occurrence);
			const BehaviourSlot* original = findIn(expectedSlots, slot.type, slot.occurrence);
			YAML::Node script;
			script["type"] = slot.type;
			script["index"] = slot.occurrence;
			if (!original) {
				script["enabled"] = slot.node["enabled"] ? YAML::Clone(slot.node["enabled"]) : YAML::Node(true);
				if (slot.node["fields"])
					script["fields"] = YAML::Clone(slot.node["fields"]);
				behaviours.push_back(script);
				diff.properties.push_back("+" + label);
				continue;
			}
			bool changed = false;
			if (!same(slot.node["enabled"], original->node["enabled"])) {
				script["enabled"] = YAML::Clone(slot.node["enabled"]);
				diff.properties.push_back(label + ".enabled");
				changed = true;
			}
			const YAML::Node fields = slot.node["fields"];
			const YAML::Node originalFields = original->node["fields"];
			if (fields && fields.IsMap()) {
				for (const auto& field : fields) {
					const std::string fieldName = field.first.as<std::string>();
					if (same(field.second, originalFields ? originalFields[fieldName] : YAML::Node()))
						continue;
					script["fields"][fieldName] = YAML::Clone(field.second);
					diff.properties.push_back(label + "." + fieldName);
					changed = true;
				}
			}
			if (changed)
				behaviours.push_back(script);
		}
		for (const BehaviourSlot& slot : expectedSlots) {
			if (!findIn(actualSlots, slot.type, slot.occurrence)) {
				YAML::Node script;
				script["type"] = slot.type;
				script["index"] = slot.occurrence;
				removedBehaviours.push_back(script);
				diff.properties.push_back(std::format("-{}#{}", slot.type, slot.occurrence));
			}
		}
		if (behaviours.size() > 0)
			diff.entry["behaviours"] = behaviours;
		if (removedBehaviours.size() > 0)
			diff.entry["removedBehaviours"] = removedBehaviours;
		return diff;
	}

	// Örneğin her entity'sinin farkı: (sahne kimliği -> fark). Kökün verisi yoksa boş.
	struct InstanceDiff {
		YAML::Node overrides{ YAML::NodeType::Map };
		std::unordered_map<UUID, std::vector<std::string>> properties;
	};

	InstanceDiff diffInstance(Entity root) {
		InstanceDiff result;
		const PrefabInstanceComponent* link = linkOf(root);
		if (!link || link->instance != root.getID() || !link->data)
			return result;
		const PrefabData& data = *link->data;
		const UUID instance = root.getID();
		Scene& scene = *root.getScene();
		const YAML::Node expected = PrefabUtility::expand(data, instance, YAML::Node());
		YAML::Node entities(YAML::NodeType::Sequence);
		YAML::Node removed(YAML::NodeType::Sequence);
		std::unordered_set<std::string> removedIds;
		for (const YAML::Node& node : expected) {
			const UUID id = readId(node, "id");
			const UUID source = readId(node[MarkerKey], "source");
			const Entity entity = scene.findByID(id);
			if (!entity || !isMemberOf(entity, instance)) {
				// Silinmiş alt nesne (parent'ı da silindiyse yalnızca en üstteki yazılır)
				std::string parent;
				Yaml::readKey(node, "parent", parent);
				if (!removedIds.contains(parent))
					removed.push_back(idText(source));
				removedIds.insert(idText(id));
				continue;
			}
			const YAML::Node actual = writeEntityNode(scene, entity, false);
			EntityDiff diff = diffEntity(actual, node, id == instance);
			if (!diff.properties.empty())
				result.properties[id] = std::move(diff.properties);
			if (diff.entry.size() > 0) {
				YAML::Node entry;
				entry["source"] = idText(source);
				for (const auto& item : diff.entry)
					entry[item.first] = item.second;
				entities.push_back(entry);
			}
		}
		if (entities.size() > 0)
			result.overrides["entities"] = entities;
		if (removed.size() > 0)
			result.overrides["removedEntities"] = removed;
		return result;
	}

	std::string emitPrefabFile(const YAML::Node& entities) {
		YAML::Emitter out;
		out << YAML::Comment("Catalyst prefab'ı");
		out << YAML::BeginMap;
		out << YAML::Key << "formatVersion" << YAML::Value << SceneSerializer::FormatVersion;
		out << YAML::Key << "entities" << YAML::Value << entities;
		out << YAML::EndMap;
		return out.c_str();
	}

	// Alt ağacın düz kayıtları; kimlikler prefab içi kimliklere (mapId) çevrilmiş, kökün parent'ı yok.
	template<typename MapId>
	YAML::Node subtreeAsPrefab(Entity root, MapId&& mapId) {
		YAML::Node list = writeSubtreeNodes(*root.getScene(), root);
		std::unordered_map<std::string, std::string> map;
		for (const YAML::Node& node : list) {
			const UUID id = readId(node, "id");
			map.emplace(idText(id), idText(mapId(id)));
		}
		remapIds(list, map);
		if (list.size() > 0)
			list[0].remove("parent");
		return list;
	}
}

// --- PrefabData ---

std::shared_ptr<const PrefabData> PrefabData::parse(UUID asset, std::string_view text, AssetManager* assets, std::string* error) {
	CATALYST_PROFILE_FUNCTION();
	const auto fail = [&](std::string message) -> std::shared_ptr<const PrefabData> {
		if (error)
			*error = std::move(message);
		return nullptr;
	};
	if (std::find(t_parsing.begin(), t_parsing.end(), asset) != t_parsing.end())
		return fail("prefab kendini içeriyor");
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return nullptr;
	const YAML::Node entities = root->IsMap() ? (*root)["entities"] : YAML::Node();
	if (!entities || !entities.IsSequence())
		return fail("entity listesi yok");

	t_parsing.push_back(asset);
	struct Guard {
		~Guard() { t_parsing.pop_back(); }
	} guard;

	auto data = std::make_shared<PrefabData>();
	data->asset = asset;
	YAML::Node flat(YAML::NodeType::Sequence);
	for (const YAML::Node& node : entities) {
		if (!isInstanceEntry(node)) {
			YAML::Node copy = YAML::Clone(node);
			copy.remove(MarkerKey);
			flat.push_back(copy);
			continue;
		}
		// İçindeki prefab örneği: o prefab'ın entity'leri (bu prefab'ın parçası olarak, bağlantısız)
		const UUID id = readId(node, "id");
		const UUID nested = readId(node, "prefab");
		data->dependencies.push_back(nested);
		const bool cycle = std::find(t_parsing.begin(), t_parsing.end(), nested) != t_parsing.end();
		const std::shared_ptr<const PrefabData> nestedData = assets && !cycle ? assets->getPrefab(nested) : nullptr;
		if (!nestedData) {
			CATALYST_CORE_WARN("Prefab {0}: içindeki {1} prefab'ı {2}; yerine boş bir entity konuldu.", idText(asset), idText(nested),
				cycle ? "kendini içeriyor" : "bulunamadı");
			YAML::Node placeholder;
			placeholder["id"] = idText(id);
			placeholder["name"] = "Eksik prefab";
			if (node["parent"])
				placeholder["parent"] = YAML::Clone(node["parent"]);
			flat.push_back(placeholder);
			continue;
		}
		YAML::Node expanded = PrefabUtility::expand(*nestedData, id, node["overrides"]);
		for (size_t i = 0; i < expanded.size(); ++i) {
			YAML::Node entity = expanded[i];
			entity.remove(MarkerKey);
			if (i == 0 && node["parent"])
				entity["parent"] = YAML::Clone(node["parent"]);
			flat.push_back(entity);
		}
	}

	// Tek kök: parent'ı listede olmayan; listenin başına alınır.
	std::unordered_set<std::string> ids;
	for (const YAML::Node& node : flat)
		ids.insert(node["id"].as<std::string>(""));
	std::vector<size_t> roots;
	for (size_t i = 0; i < flat.size(); ++i) {
		std::string parent;
		if (!Yaml::readKey(flat[i], "parent", parent) || !ids.contains(parent))
			roots.push_back(i);
	}
	if (roots.size() != 1)
		return fail(std::format("prefab'ın tek bir kök nesnesi olmalı ({} kök var)", roots.size()));
	YAML::Node ordered(YAML::NodeType::Sequence);
	ordered.push_back(flat[roots[0]]);
	for (size_t i = 0; i < flat.size(); ++i) {
		if (i != roots[0])
			ordered.push_back(flat[i]);
	}
	ordered[0].remove("parent");
	for (const YAML::Node& node : ordered)
		data->ids.push_back(readId(node, "id"));
	data->root = data->ids.front();
	Yaml::readKey(ordered[0], "name", data->name);
	data->entities = ordered;
	return data;
}

// --- PrefabUtility ---

UUID PrefabUtility::deriveId(UUID instance, UUID local) {
	if (!instance.isValid() || !local.isValid())
		return UUID::invalid();
	return UUID(mix(instance.getValue() ^ mix(local.getValue() ^ Salt)));
}

UUID PrefabUtility::localId(UUID instance, UUID sceneId) {
	if (!instance.isValid() || !sceneId.isValid())
		return UUID::invalid();
	return UUID(unmix(unmix(sceneId.getValue()) ^ instance.getValue()) ^ Salt);
}

bool PrefabUtility::isPartOfInstance(Entity entity) {
	return linkOf(entity) != nullptr;
}

bool PrefabUtility::isInstanceRoot(Entity entity) {
	const PrefabInstanceComponent* link = linkOf(entity);
	return link && link->instance == entity.getID();
}

Entity PrefabUtility::getInstanceRoot(Entity entity) {
	const PrefabInstanceComponent* link = linkOf(entity);
	return link ? entity.getScene()->findByID(link->instance) : Entity();
}

UUID PrefabUtility::getPrefab(Entity entity) {
	const PrefabInstanceComponent* link = linkOf(entity);
	return link ? link->prefab : UUID::invalid();
}

std::vector<Entity> PrefabUtility::getInstanceRoots(Scene& scene, UUID prefab) {
	std::vector<Entity> roots;
	entt::registry& registry = SceneHost::getRegistry(scene);
	for (const auto [handle, link] : registry.view<PrefabInstanceComponent>().each()) {
		if (link.instance == registry.get<IDComponent>(handle).id && (!prefab.isValid() || link.prefab == prefab))
			roots.push_back(SceneHost::makeEntity(scene, handle));
	}
	return roots;
}

YAML::Node PrefabUtility::expand(const PrefabData& data, UUID instance, const YAML::Node& overrides) {
	YAML::Node list = YAML::Clone(data.entities);
	std::unordered_map<std::string, std::string> map;
	std::unordered_map<std::string, UUID> sourceOf;
	map.reserve(data.ids.size());
	for (const UUID local : data.ids) {
		const UUID id = local == data.root ? instance : deriveId(instance, local);
		map.emplace(idText(local), idText(id));
		sourceOf.emplace(idText(id), local);
	}
	remapIds(list, map);
	if (list.size() > 0)
		list[0].remove("parent");

	if (overrides && overrides.IsMap()) {
		std::unordered_map<std::string, YAML::Node> byId;
		for (YAML::Node node : list)
			byId.emplace(node["id"].as<std::string>(""), node);
		if (const YAML::Node entries = overrides["entities"]; entries && entries.IsSequence()) {
			for (const YAML::Node& entry : entries) {
				const UUID source = readId(entry, "source");
				const UUID id = source == data.root ? instance : deriveId(instance, source);
				if (const auto it = byId.find(idText(id)); it != byId.end())
					applyEntityOverride(it->second, entry);
			}
		}
		if (const YAML::Node removed = overrides["removedEntities"]; removed && removed.IsSequence() && removed.size() > 0) {
			std::unordered_set<std::string> drop;
			for (const YAML::Node& local : removed) {
				UUID source = UUID::invalid();
				if (Yaml::read(local, source) && source != data.root)
					drop.insert(idText(deriveId(instance, source)));
			}
			YAML::Node kept(YAML::NodeType::Sequence);
			for (const YAML::Node& node : list) {
				const std::string id = node["id"].as<std::string>("");
				std::string parent;
				Yaml::readKey(node, "parent", parent);
				if (drop.contains(id) || drop.contains(parent))
					drop.insert(id);	// alt nesneleri de
				else
					kept.push_back(node);
			}
			list = kept;
		}
	}

	for (YAML::Node node : list) {
		const std::string id = node["id"].as<std::string>("");
		YAML::Node marker(YAML::NodeType::Map);
		marker.SetStyle(YAML::EmitterStyle::Flow);
		marker["asset"] = idText(data.asset);
		marker["instance"] = idText(instance);
		const auto it = sourceOf.find(id);
		marker["source"] = idText(it != sourceOf.end() ? it->second : UUID::invalid());
		node[MarkerKey] = marker;
	}
	return list;
}

YAML::Node PrefabUtility::getOverrides(Entity root) {
	return diffInstance(root).overrides;
}

std::vector<std::string> PrefabUtility::getOverriddenProperties(Entity entity) {
	const Entity root = getInstanceRoot(entity);
	if (!root)
		return {};
	InstanceDiff diff = diffInstance(root);
	const auto it = diff.properties.find(entity.getID());
	return it != diff.properties.end() ? std::move(it->second) : std::vector<std::string>{};
}

PrefabUtility::OverrideSummary PrefabUtility::summarizeOverrides(Entity entity) {
	OverrideSummary summary;
	const Entity root = getInstanceRoot(entity);
	if (!root)
		return summary;
	InstanceDiff diff = diffInstance(root);
	summary.instanceHasOverrides = !diff.properties.empty() || diff.overrides["removedEntities"];
	if (const auto it = diff.properties.find(entity.getID()); it != diff.properties.end())
		summary.properties = std::move(it->second);
	return summary;
}

bool PrefabUtility::hasOverrides(Entity root) {
	const InstanceDiff diff = diffInstance(root);
	return !diff.properties.empty() || diff.overrides["removedEntities"];
}

void PrefabUtility::sync(Entity root, std::shared_ptr<const PrefabData> data, const YAML::Node& overrides) {
	CATALYST_PROFILE_FUNCTION();
	if (!root || !data)
		return;
	Scene& scene = *root.getScene();
	entt::registry& registry = SceneHost::getRegistry(scene);
	const UUID instance = root.getID();
	const YAML::Node desired = expand(*data, instance, overrides);

	// 1) Entity'ler, adları, hiyerarşi ve bağlantılar
	std::vector<std::pair<Entity, YAML::Node>> entities;
	std::unordered_set<UUID> wanted;
	std::unordered_map<UUID, size_t> childIndex;	// parent -> örneğin çocuklarından kaçıncısı
	for (const YAML::Node& node : desired) {
		const UUID id = readId(node, "id");
		const bool isRoot = id == instance;
		std::string name = "Entity";
		Yaml::readKey(node, "name", name);
		const Entity parent = isRoot ? root.getParent() : scene.findByID(readId(node, "parent"));
		Entity entity = scene.findByID(id);
		if (!entity)
			entity = SceneHost::createEntity(scene, id, name, parent);
		else if (!isRoot && entity.getParent() != parent)
			entity.setParent(parent, false);
		if (!entity)
			continue;
		entity.setName(name);
		std::string tag;
		Yaml::readKey(node, "tag", tag);
		entity.setTag(tag);
		bool active = true;
		Yaml::readKey(node, "active", active);
		entity.setActive(active);
		entity.setLayer(layerOf(node));
		PrefabInstanceComponent link;
		link.prefab = data->asset;
		link.instance = instance;
		link.source = readId(node[MarkerKey], "source");
		if (isRoot)
			link.data = data;
		registry.emplace_or_replace<PrefabInstanceComponent>(SceneHost::getHandle(entity), std::move(link));
		if (!isRoot) {
			// Prefab'daki kardeş sırası (örneğe eklenen alt nesneler sonda kalır)
			size_t& index = childIndex[parent ? parent.getID() : UUID::invalid()];
			SceneHost::setSiblingIndex(entity, index++);
		}
		wanted.insert(id);
		entities.emplace_back(entity, node);
	}

	// 2) Prefab'dan çıkmış (ya da override'la silinmiş) entity'ler. Onlara eklenmiş alt nesneler örneğin köküne taşınır.
	std::vector<Entity> stale;
	for (const auto [handle, link] : registry.view<PrefabInstanceComponent>().each()) {
		if (link.instance == instance && !wanted.contains(registry.get<IDComponent>(handle).id))
			stale.push_back(SceneHost::makeEntity(scene, handle));
	}
	for (const Entity entity : stale) {
		if (!entity)
			continue;
		std::vector<Entity> subtree{ entity };
		for (size_t i = 0; i < subtree.size(); ++i) {
			for (const Entity child : subtree[i].getChildren()) {
				if (isMemberOf(child, instance))
					subtree.push_back(child);
				else
					child.setParent(root, true);
			}
		}
		scene.destroy(entity);
	}

	// 3) Bileşenler ve script'ler (Entity referansları bütün entity'ler kurulduktan sonra çözülür)
	for (const auto& [entity, node] : entities)
		applyEntityData(scene, entity, node);
	SceneHost::updateTransforms(scene);
}

void PrefabUtility::revert(Entity root, AssetManager& assets) {
	const PrefabInstanceComponent* link = linkOf(root);
	if (!link || link->instance != root.getID())
		return;
	std::shared_ptr<const PrefabData> data = assets.getPrefab(link->prefab);
	if (!data)
		data = link->data;
	if (!data)
		return;
	// Yalnızca kökün konumu ve dönüşü kalır.
	const YAML::Node actual = writeEntityNode(*root.getScene(), root, false);
	YAML::Node entry;
	entry["source"] = idText(data->root);
	for (const char* field : { "position", "rotation" }) {
		if (actual["components"]["Transform"][field])
			entry["components"]["Transform"][field] = YAML::Clone(actual["components"]["Transform"][field]);
	}
	YAML::Node overrides;
	overrides["entities"].push_back(entry);
	sync(root, data, overrides);
}

std::string PrefabUtility::createPrefabText(Entity root) {
	if (!root)
		return {};
	const UUID instance = root.getID();
	return emitPrefabFile(subtreeAsPrefab(root, [&](UUID id) { return id == instance ? instance : localId(instance, id); }));
}

void PrefabUtility::link(Entity root, UUID prefab, AssetManager& assets) {
	const std::shared_ptr<const PrefabData> data = assets.getPrefab(prefab);
	if (!root || !data)
		return;
	Scene& scene = *root.getScene();
	entt::registry& registry = SceneHost::getRegistry(scene);
	const UUID instance = root.getID();
	const std::unordered_set<UUID> locals(data->ids.begin(), data->ids.end());
	std::vector<Entity> subtree{ root };
	for (size_t i = 0; i < subtree.size(); ++i) {
		const Entity entity = subtree[i];
		const UUID source = entity == root ? data->root : localId(instance, entity.getID());
		if (locals.contains(source)) {
			PrefabInstanceComponent link;
			link.prefab = prefab;
			link.instance = instance;
			link.source = source;
			if (entity == root)
				link.data = data;
			registry.emplace_or_replace<PrefabInstanceComponent>(SceneHost::getHandle(entity), std::move(link));
		}
		for (const Entity child : entity.getChildren())
			subtree.push_back(child);
	}
}

void PrefabUtility::unpack(Entity root) {
	if (!root)
		return;
	entt::registry& registry = SceneHost::getRegistry(*root.getScene());
	const UUID instance = root.getID();
	std::vector<entt::entity> members;
	for (const auto [handle, link] : registry.view<PrefabInstanceComponent>().each()) {
		if (link.instance == instance)
			members.push_back(handle);
	}
	for (const entt::entity handle : members)
		registry.remove<PrefabInstanceComponent>(handle);
}

Entity PrefabUtility::instantiate(Scene& scene, UUID prefab, Entity parent, UUID id) {
	AssetManager* assets = AssetManager::getCurrent();
	if (!assets || !assets->getPrefab(prefab) || !id.isValid())
		return {};
	YAML::Node entry;
	entry["id"] = idText(id);
	entry["prefab"] = idText(prefab);
	if (parent && parent.getScene() == &scene)
		entry["parent"] = idText(parent.getID());
	YAML::Node list(YAML::NodeType::Sequence);
	list.push_back(entry);
	std::vector<Entity> roots;
	readEntityList(scene, list, {}, &roots, nullptr);
	SceneHost::updateTransforms(scene);
	return roots.empty() ? Entity() : roots.front();
}

std::string PrefabUtility::createApplyText(Entity root) {
	const PrefabInstanceComponent* link = linkOf(root);
	if (!link || link->instance != root.getID() || !link->data)
		return {};
	const PrefabData& data = *link->data;
	const UUID instance = root.getID();
	YAML::Node list = subtreeAsPrefab(root, [&](UUID id) {
		if (id == instance)
			return data.root;
		const Entity entity = root.getScene()->findByID(id);
		const PrefabInstanceComponent* member = linkOf(entity);
		return member && member->instance == instance ? member->source : localId(instance, id);
	});
	// Kökün konumu ve dönüşü prefab'ınki kalır (örneğin sahnedeki yeri prefab'a yazılmaz).
	const YAML::Node original = data.entities[0]["components"]["Transform"];
	if (list.size() > 0 && original) {
		for (const char* field : { "position", "rotation" }) {
			if (original[field])
				list[0]["components"]["Transform"][field] = YAML::Clone(original[field]);
		}
	}
	return emitPrefabFile(list);
}

size_t PrefabUtility::propagate(Scene& scene, AssetManager& assets) {
	size_t updated = 0;
	for (const Entity root : getInstanceRoots(scene)) {
		const PrefabInstanceComponent* link = linkOf(root);
		if (!link)
			continue;
		const std::shared_ptr<const PrefabData> current = assets.getPrefab(link->prefab);
		if (!current || current == link->data)
			continue;
		// Override'lar örneğin eşitlendiği eski veriye göre; yeni veriyle yeniden kurulur.
		const YAML::Node overrides = getOverrides(root);
		sync(root, current, overrides);
		++updated;
	}
	return updated;
}
