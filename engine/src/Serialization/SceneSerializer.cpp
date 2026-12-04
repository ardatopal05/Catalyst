#include "Serialization/SceneSerializer.h"
#include "Core/FileSystem/PathText.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/Transform.h"
#include "Core/Assert.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Asset/AssetManager.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Prefab.h"
#include "Scene/SceneHost.h"
#include "Serialization/SceneSerializerInternal.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace Catalyst;
using namespace Catalyst::Reflection;
using Catalyst::SceneSerializerInternal::ReadOptions;

namespace {
	// setScriptsPending: oyun kodu yüklenmeyi bekliyor (bulunamayan script'ler için uyarı yazılmaz).
	bool s_scriptsPending = false;

	constexpr const char* VersionKey = "_version";

	// --- AnimationCurve: { wrap: Clamp, keys: [[zaman, değer, giriş eğimi, çıkış eğimi, Smooth], ...] } ---

	const char* tangentModeName(CurveTangentMode mode) {
		switch (mode) {
		case CurveTangentMode::Linear: return "Linear";
		case CurveTangentMode::Constant: return "Constant";
		case CurveTangentMode::Free: return "Free";
		default: return "Smooth";
		}
	}

	CurveTangentMode tangentModeFromName(const std::string& name) {
		return name == "Linear" ? CurveTangentMode::Linear : name == "Constant" ? CurveTangentMode::Constant
			: name == "Free" ? CurveTangentMode::Free : CurveTangentMode::Smooth;
	}

	void writeCurve(YAML::Emitter& out, const AnimationCurve& curve) {
		out << YAML::Flow << YAML::BeginMap;
		out << YAML::Key << "wrap" << YAML::Value
			<< (curve.wrapMode == CurveWrapMode::Loop ? "Loop" : curve.wrapMode == CurveWrapMode::PingPong ? "PingPong" : "Clamp");
		out << YAML::Key << "keys" << YAML::Value << YAML::BeginSeq;
		for (const Keyframe& key : curve.getKeys())
			out << YAML::Flow << YAML::BeginSeq << key.time << key.value << key.inTangent << key.outTangent << tangentModeName(key.mode) << YAML::EndSeq;
		out << YAML::EndSeq << YAML::EndMap;
	}

	void readCurve(const YAML::Node& node, AnimationCurve& curve) {
		if (!node.IsMap())
			return;
		std::string wrap;
		Yaml::readKey(node, "wrap", wrap);
		curve.wrapMode = wrap == "Loop" ? CurveWrapMode::Loop : wrap == "PingPong" ? CurveWrapMode::PingPong : CurveWrapMode::Clamp;
		std::vector<Keyframe> keys;
		if (const YAML::Node list = node["keys"]; list && list.IsSequence()) {
			for (const YAML::Node& entry : list) {
				if (!entry.IsSequence() || entry.size() < 2)
					continue;
				Keyframe key;
				Yaml::read(entry[0], key.time);
				Yaml::read(entry[1], key.value);
				if (entry.size() >= 4) {
					Yaml::read(entry[2], key.inTangent);
					Yaml::read(entry[3], key.outTangent);
				}
				std::string mode;
				if (entry.size() >= 5 && Yaml::read(entry[4], mode))
					key.mode = tangentModeFromName(mode);
				keys.push_back(key);
			}
		}
		curve.setKeys(std::move(keys));
	}

	struct MigrationRegistry {
		std::mutex mutex;
		std::map<std::string, std::vector<SceneSerializer::Migration>, std::less<>> migrations;
	};

	MigrationRegistry& migrations() {
		static MigrationRegistry registry;
		return registry;
	}

	// --- Tek bir değer (alan ya da dizi elemanı) ---

	UUID assetID(FieldKind kind, const void* value) {
		switch (kind) {
		case FieldKind::Texture: return static_cast<const Texture*>(value)->getID();
		case FieldKind::Mesh: return static_cast<const Mesh*>(value)->getID();
		case FieldKind::Material: return static_cast<const Material*>(value)->getID();
		case FieldKind::Prefab: return static_cast<const Prefab*>(value)->getID();
		case FieldKind::AudioClip: return static_cast<const AudioClip*>(value)->getID();
		case FieldKind::AnimationClip: return static_cast<const AnimationClip*>(value)->getID();
		case FieldKind::Font: return static_cast<const Font*>(value)->getID();
		default: return UUID::invalid();
		}
	}

	int64_t readEnumValue(const void* value, size_t size) {
		switch (size) {
		case 1: return *static_cast<const int8_t*>(value);
		case 2: return *static_cast<const int16_t*>(value);
		case 4: return *static_cast<const int32_t*>(value);
		default: return *static_cast<const int64_t*>(value);
		}
	}

	void writeEnumValue(void* value, size_t size, int64_t number) {
		switch (size) {
		case 1: *static_cast<int8_t*>(value) = static_cast<int8_t>(number); break;
		case 2: *static_cast<int16_t*>(value) = static_cast<int16_t>(number); break;
		case 4: *static_cast<int32_t*>(value) = static_cast<int32_t>(number); break;
		default: *static_cast<int64_t*>(value) = number; break;
		}
	}

	void writeValue(YAML::Emitter& out, FieldKind kind, const void* value, size_t size, const std::string& enumName) {
		switch (kind) {
		case FieldKind::Bool: out << *static_cast<const bool*>(value); break;
		case FieldKind::Int: out << *static_cast<const int32_t*>(value); break;
		case FieldKind::UInt: out << *static_cast<const uint32_t*>(value); break;
		case FieldKind::Int64: out << *static_cast<const int64_t*>(value); break;
		case FieldKind::UInt64: out << *static_cast<const uint64_t*>(value); break;
		case FieldKind::Float: out << *static_cast<const float*>(value); break;
		case FieldKind::Double: out << *static_cast<const double*>(value); break;
		case FieldKind::String: out << YAML::DoubleQuoted << *static_cast<const std::string*>(value); break;
		case FieldKind::Vector2: Yaml::write(out, *static_cast<const Vector2*>(value)); break;
		case FieldKind::Vector3: Yaml::write(out, *static_cast<const Vector3*>(value)); break;
		case FieldKind::Vector4: Yaml::write(out, *static_cast<const Vector4*>(value)); break;
		case FieldKind::Quaternion: Yaml::write(out, *static_cast<const Quaternion*>(value)); break;
		case FieldKind::Color: Yaml::write(out, *static_cast<const Color*>(value)); break;
		case FieldKind::Curve: writeCurve(out, *static_cast<const AnimationCurve*>(value)); break;
		case FieldKind::UUID: Yaml::write(out, *static_cast<const UUID*>(value)); break;
		case FieldKind::Enum: {
			const int64_t number = readEnumValue(value, size);
			const EnumInfo* info = findEnum(enumName);
			const EnumValue* entry = info ? info->find(number) : nullptr;
			if (entry)
				out << entry->name;
			else
				out << number;
			break;
		}
		case FieldKind::Entity: {
			const Entity& entity = *static_cast<const Entity*>(value);
			if (entity.isValid())
				Yaml::write(out, entity.getID());
			else
				out << YAML::Null;
			break;
		}
		case FieldKind::Texture:
		case FieldKind::Mesh:
		case FieldKind::Material:
		case FieldKind::Prefab:
		case FieldKind::AudioClip:
		case FieldKind::AnimationClip:
		case FieldKind::Font: {
			const UUID id = assetID(kind, value);
			if (id.isValid())
				Yaml::write(out, id);
			else
				out << YAML::Null;
			break;
		}
		case FieldKind::Array:
			out << YAML::Null;	// dizi içinde dizi yok
			break;
		}
	}

	bool isNull(const YAML::Node& node) {
		return node.IsNull() || (node.IsScalar() && (node.Scalar().empty() || node.Scalar() == "~" || node.Scalar() == "null"));
	}

	void readValue(const YAML::Node& node, FieldKind kind, void* value, size_t size, const std::string& enumName, const Scene* scene) {
		switch (kind) {
		case FieldKind::Bool: Yaml::read(node, *static_cast<bool*>(value)); break;
		case FieldKind::Int: {
			int64_t number = 0;
			if (Yaml::read(node, number))
				*static_cast<int32_t*>(value) = static_cast<int32_t>(number);
			break;
		}
		case FieldKind::UInt: {
			uint64_t number = 0;
			if (Yaml::read(node, number))
				*static_cast<uint32_t*>(value) = static_cast<uint32_t>(number);
			break;
		}
		case FieldKind::Int64: Yaml::read(node, *static_cast<int64_t*>(value)); break;
		case FieldKind::UInt64: Yaml::read(node, *static_cast<uint64_t*>(value)); break;
		case FieldKind::Float: Yaml::read(node, *static_cast<float*>(value)); break;
		case FieldKind::Double: Yaml::read(node, *static_cast<double*>(value)); break;
		case FieldKind::String: Yaml::read(node, *static_cast<std::string*>(value)); break;
		case FieldKind::Vector2: Yaml::read(node, *static_cast<Vector2*>(value)); break;
		case FieldKind::Vector3: Yaml::read(node, *static_cast<Vector3*>(value)); break;
		case FieldKind::Vector4: Yaml::read(node, *static_cast<Vector4*>(value)); break;
		case FieldKind::Quaternion: Yaml::read(node, *static_cast<Quaternion*>(value)); break;
		case FieldKind::Color: Yaml::read(node, *static_cast<Color*>(value)); break;
		case FieldKind::Curve: readCurve(node, *static_cast<AnimationCurve*>(value)); break;
		case FieldKind::UUID: Yaml::read(node, *static_cast<UUID*>(value)); break;
		case FieldKind::Enum: {
			std::string name;
			int64_t number = 0;
			const EnumInfo* info = findEnum(enumName);
			if (Yaml::read(node, name) && info && info->find(name))
				writeEnumValue(value, size, info->find(name)->value);
			else if (Yaml::read(node, number))
				writeEnumValue(value, size, number);
			break;
		}
		case FieldKind::Entity: {
			Entity& entity = *static_cast<Entity*>(value);
			UUID id = UUID::invalid();
			entity = !isNull(node) && Yaml::read(node, id) && scene ? scene->findByID(id) : Entity();
			break;
		}
		case FieldKind::Texture:
		case FieldKind::Mesh:
		case FieldKind::Material:
		case FieldKind::Prefab:
		case FieldKind::AudioClip:
		case FieldKind::AnimationClip:
		case FieldKind::Font: {
			UUID id = UUID::invalid();
			if (!isNull(node))
				Yaml::read(node, id);
			if (kind == FieldKind::Texture)
				*static_cast<Texture*>(value) = Texture(id);
			else if (kind == FieldKind::Mesh)
				*static_cast<Mesh*>(value) = Mesh(id);
			else if (kind == FieldKind::Prefab)
				*static_cast<Prefab*>(value) = Prefab(id);
			else if (kind == FieldKind::AudioClip)
				*static_cast<AudioClip*>(value) = AudioClip(id);
			else if (kind == FieldKind::AnimationClip)
				*static_cast<AnimationClip*>(value) = AnimationClip(id);
			else if (kind == FieldKind::Font)
				*static_cast<Font*>(value) = Font(id);
			else
				*static_cast<Material*>(value) = Material(id);
			break;
		}
		case FieldKind::Array:
			break;
		}
	}

	// Kayıtlı yükseltmeleri sırayla uygular (dosyadaki sürümden güncel sürüme).
	void migrate(YAML::Node& data, std::string_view typeName, uint32_t fileVersion, uint32_t currentVersion) {
		if (fileVersion >= currentVersion)
			return;
		std::vector<SceneSerializer::Migration> steps;
		{
			MigrationRegistry& registry = migrations();
			std::lock_guard lock(registry.mutex);
			if (const auto it = registry.migrations.find(typeName); it != registry.migrations.end())
				steps = it->second;
		}
		for (uint32_t version = fileVersion; version < currentVersion; ++version) {
			for (const SceneSerializer::Migration& step : steps)
				step(data, version);
		}
	}

	uint32_t readVersion(const YAML::Node& node) {
		int64_t version = 1;
		if (node.IsMap() && node[VersionKey])
			Yaml::read(node[VersionKey], version);
		return static_cast<uint32_t>(version > 0 ? version : 1);
	}

	using SceneSerializerInternal::remapIds;

	constexpr const char* PrefabMarkerKey = "_prefab";	// örneğin parçası (asset, instance, source)
	constexpr const char* MissingPrefabKey = "_missing";	// bulunamayan prefab'ın kaydı (metin)

	bool isInstanceEntry(const YAML::Node& node) {
		return node.IsMap() && node["prefab"] && !node["components"];
	}

	// Prefab'ı bulunamayan örnek kaydının yer tutucusu: kayıt olduğu gibi saklanır.
	YAML::Node missingPrefabPlaceholder(const YAML::Node& entry) {
		YAML::Node node;
		node["id"] = entry["id"];
		UUID prefab = UUID::invalid();
		Yaml::readKey(entry, "prefab", prefab);
		node["name"] = std::format("Eksik prefab ({})", Yaml::formatUUID(prefab));
		if (entry["parent"])
			node["parent"] = entry["parent"];
		node[MissingPrefabKey] = YAML::Dump(entry);
		return node;
	}

	// Örnek kayıtlarını (id + prefab + override'lar) prefab'ın entity'lerine açar; diğer kayıtlar olduğu gibi.
	YAML::Node expandInstances(const YAML::Node& entities) {
		YAML::Node result(YAML::NodeType::Sequence);
		AssetManager* assets = AssetManager::getCurrent();
		for (const YAML::Node& node : entities) {
			if (!isInstanceEntry(node)) {
				result.push_back(node);
				continue;
			}
			UUID id = UUID::invalid(), prefab = UUID::invalid();
			Yaml::readKey(node, "id", id);
			Yaml::readKey(node, "prefab", prefab);
			const std::shared_ptr<const PrefabData> data = assets && prefab.isValid() ? assets->getPrefab(prefab) : nullptr;
			if (!data || !id.isValid()) {
				CATALYST_CORE_WARN("Sahne dosyası: {0} kimlikli prefab bulunamadı; yer tutucu konuldu (kaydı korunuyor).", Yaml::formatUUID(prefab));
				result.push_back(missingPrefabPlaceholder(node));
				continue;
			}
			YAML::Node expanded = PrefabUtility::expand(*data, id, node["overrides"]);
			if (expanded.size() > 0 && node["parent"])
				expanded[0]["parent"] = node["parent"];
			for (const YAML::Node& entity : expanded)
				result.push_back(entity);
		}
		return result;
	}

	// Sahne dosyasındaki ve kopyala/yapıştır metnindeki entity listesi (hiyerarşi sırasıyla, önce parent'lar).
	// Bir Behaviour'un alanlarının tip bilgisi. Yalnızca Behaviour olarak kaydedilmiş tip: aynı adlı bir bileşenin
	// (ör. motorun Light'ı) alanları bir Behaviour'un belleğine uygulanmasın.
	const TypeInfo* findBehaviourFields(std::string_view name) {
		const TypeInfo* type = findType(name);
		return type && type->kind == TypeKind::Behaviour ? type : nullptr;
	}

	// Tek bir Behaviour: { type, enabled, fields }.
	void writeBehaviour(YAML::Emitter& out, const ScriptInstance& instance) {
		out << YAML::BeginMap;
		out << YAML::Key << "type" << YAML::Value << instance.type->name;
		out << YAML::Key << "enabled" << YAML::Value << instance.behaviour->isEnabled();
		if (const TypeInfo* type = findBehaviourFields(instance.type->name); type && !type->fields.empty()) {
			out << YAML::Key << "fields" << YAML::Value;
			ReflectionSerializer::write(out, *type, instance.behaviour.get());
		}
		out << YAML::EndMap;
	}

	// Tipi kayıtlıysa Behaviour'u entity'ye ekler ve alanlarını okur (dosyada olmayanlar varsayılanında kalır,
	// bilinmeyenler atlanır). Tip bulunamazsa false; entity'ye dokunulmaz.
	bool readBehaviour(Scene& scene, Entity entity, const YAML::Node& script) {
		std::string typeName;
		Yaml::readKey(script, "type", typeName);
		const Catalyst::Detail::BehaviourType* behaviourType = ComponentRegistry::findBehaviourType(typeName);
		if (!behaviourType)
			return false;
		Behaviour& behaviour = SceneHost::addBehaviour(entity, *behaviourType);
		bool enabled = true;
		if (Yaml::readKey(script, "enabled", enabled))
			behaviour.setEnabled(enabled);
		if (const TypeInfo* type = findBehaviourFields(typeName); type && script["fields"])
			ReflectionSerializer::read(script["fields"], *type, &behaviour, &scene);
		return true;
	}

	bool readEntities(Scene& scene, const YAML::Node& source, const ReadOptions& options, std::vector<Entity>* roots,
		std::vector<Entity>* createdEntities = nullptr) {
		YAML::Node entities = source;
		if (options.newIds) {
			entities = YAML::Clone(source);
			// Yeni kimlikler. Bir prefab örneğinin entity'leri örneğin kimliğinden türetildiği için örneğe yeni kimlik verilince
			// onlarınki de türetilerek değişir (ona eklenmiş alt nesnelerin parent'ları da).
			std::unordered_map<std::string, std::string> idMap;
			AssetManager* assets = AssetManager::getCurrent();
			for (YAML::Node node : entities) {
				UUID id = UUID::invalid();
				if (!Yaml::readKey(node, "id", id) || !id.isValid())
					continue;
				const UUID fresh;
				idMap.emplace(Yaml::formatUUID(id), Yaml::formatUUID(fresh));
				if (isInstanceEntry(node)) {
					UUID prefab = UUID::invalid();
					Yaml::readKey(node, "prefab", prefab);
					if (const std::shared_ptr<const PrefabData> data = assets ? assets->getPrefab(prefab) : nullptr) {
						for (const UUID local : data->ids) {
							if (local != data->root)
								idMap.emplace(Yaml::formatUUID(PrefabUtility::deriveId(id, local)), Yaml::formatUUID(PrefabUtility::deriveId(fresh, local)));
						}
					}
				}
				// Bir örneğin parçasının yeni kimlikli kopyası örneğe bağlı olamaz: sıradan entity olur.
				if (node.IsMap() && node[PrefabMarkerKey])
					node.remove(PrefabMarkerKey);
			}
			remapIds(entities, idMap);
		}
		entities = expandInstances(entities);
		// Metinden kurulurken eklenen Behaviour'ların onCreate'i alanları okunduktan sonra (çağıranda).
		SceneData& sceneData = SceneHost::getData(scene);
		++sceneData.loadDepth;
		struct LoadGuard {
			SceneData& data;
			~LoadGuard() { --data.loadDepth; }
		} loadGuard{ sceneData };
		std::unordered_map<UUID, bool> inList;
		for (const YAML::Node& node : entities) {
			UUID id = UUID::invalid();
			if (Yaml::readKey(node, "id", id))
				inList[id] = true;
		}

		// 1) Entity'ler ve hiyerarşi: bileşenlerdeki entity referansları ikinci adımda bulunabilsin.
		std::vector<std::pair<Entity, YAML::Node>> created;
		created.reserve(entities.size());
		for (const YAML::Node& node : entities) {
			UUID id = UUID::invalid();
			std::string entityName = "Entity";
			if (!Yaml::readKey(node, "id", id) || !id.isValid()) {
				CATALYST_CORE_WARN("Sahne dosyası: kimliği olmayan bir entity atlandı.");
				continue;
			}
			Yaml::readKey(node, "name", entityName);
			UUID parentID = UUID::invalid();
			Entity parent;
			const bool hasParent = Yaml::readKey(node, "parent", parentID) && parentID.isValid();
			const bool isRoot = !hasParent || !inList.contains(parentID);
			if (isRoot && options.overrideRootParent) {
				parent = options.rootParent;
			}
			else if (hasParent) {
				parent = scene.findByID(parentID);
				if (!parent)
					CATALYST_CORE_WARN("Sahne dosyası: '{0}' entity'sinin parent'ı bulunamadı; kök olarak eklendi.", entityName);
			}
			const Entity entity = SceneHost::createEntity(scene, id, entityName, parent);
			if (!entity) {
				CATALYST_CORE_WARN("Sahne dosyası: '{0}' kimliği iki kez kullanılmış; ikincisi atlandı.", entityName);
				continue;
			}
			std::string tag;
			bool active = true;
			int64_t layer = 0;
			if (Yaml::readKey(node, "tag", tag))
				entity.setTag(tag);
			if (Yaml::readKey(node, "layer", layer))
				entity.setLayer(static_cast<int>(layer));
			if (Yaml::readKey(node, "active", active))
				entity.setActive(active);
			// Prefab örneğinin parçası / bulunamayan prefab'ın yer tutucusu
			entt::registry& entityRegistry = SceneHost::getRegistry(scene);
			if (const YAML::Node marker = node[PrefabMarkerKey]; marker && marker.IsMap()) {
				PrefabInstanceComponent link;
				Yaml::readKey(marker, "asset", link.prefab);
				Yaml::readKey(marker, "instance", link.instance);
				Yaml::readKey(marker, "source", link.source);
				if (link.instance == id) {
					AssetManager* assets = AssetManager::getCurrent();
					link.data = assets ? assets->getPrefab(link.prefab) : nullptr;
				}
				entityRegistry.emplace_or_replace<PrefabInstanceComponent>(SceneHost::getHandle(entity), std::move(link));
			}
			if (std::string missing; Yaml::readKey(node, MissingPrefabKey, missing))
				entityRegistry.emplace_or_replace<MissingPrefabComponent>(SceneHost::getHandle(entity), MissingPrefabComponent{ std::move(missing) });
			created.emplace_back(entity, node);
			if (roots && isRoot)
				roots->push_back(entity);
			if (createdEntities)
				createdEntities->push_back(entity);
		}

		// 2) Bileşenler ve Behaviour'lar
		entt::registry& registry = SceneHost::getRegistry(scene);
		for (const auto& [entity, node] : created) {
			const entt::entity handle = SceneHost::getHandle(entity);
			if (const YAML::Node components = node["components"]; components && components.IsMap()) {
				for (const auto& entry : components) {
					std::string typeName;
					if (!Yaml::read(entry.first, typeName))
						continue;
					const ComponentType* component = ComponentRegistry::find(typeName);
					const TypeInfo* type = findType(typeName);
					if (!component || !type) {
						CATALYST_CORE_WARN("Sahne dosyası: '{0}' üzerindeki '{1}' bileşeni bilinmiyor; verisi korunuyor.", entity.getName(), typeName);
						registry.get_or_emplace<UnresolvedDataComponent>(handle).components.emplace_back(typeName, YAML::Dump(entry.second));
						continue;
					}
					ReflectionSerializer::read(entry.second, *type, component->add(registry, handle), &scene);
				}
			}
			if (const YAML::Node behaviours = node["behaviours"]; behaviours && behaviours.IsSequence()) {
				for (const YAML::Node& script : behaviours) {
					if (readBehaviour(scene, entity, script))
						continue;
					std::string typeName;
					Yaml::readKey(script, "type", typeName);
					if (s_scriptsPending) {
						CATALYST_CORE_TRACE("Sahne dosyası: '{0}' üzerindeki '{1}' script'i oyun kodu yüklenince bağlanacak.", entity.getName(), typeName);
					}
					else {
						CATALYST_CORE_WARN("Sahne dosyası: '{0}' üzerindeki '{1}' script'i bulunamadı (adı değişmiş ya da derlenmemiş olabilir); verisi korunuyor.",
							entity.getName(), typeName);
					}
					registry.get_or_emplace<UnresolvedDataComponent>(handle).behaviours.push_back(YAML::Dump(script));
				}
			}
		}
		return true;
	}

	void writeEntity(YAML::Emitter& out, const Scene& scene, Entity entity, bool prefabMarker) {
		const entt::registry& registry = SceneHost::getRegistry(scene);
		const entt::entity handle = SceneHost::getHandle(entity);
		out << YAML::BeginMap;
		out << YAML::Key << "id" << YAML::Value;
		Yaml::write(out, entity.getID());
		out << YAML::Key << "name" << YAML::Value << YAML::DoubleQuoted << entity.getName();
		out << YAML::Key << "tag" << YAML::Value << YAML::DoubleQuoted << entity.getTag();
		out << YAML::Key << "active" << YAML::Value << entity.isActive();
		if (entity.getLayer() != 0)
			out << YAML::Key << "layer" << YAML::Value << entity.getLayer();
		if (const Entity parent = entity.getParent()) {
			out << YAML::Key << "parent" << YAML::Value;
			Yaml::write(out, parent.getID());
		}
		if (const PrefabInstanceComponent* link = prefabMarker ? registry.try_get<PrefabInstanceComponent>(handle) : nullptr) {
			out << YAML::Key << PrefabMarkerKey << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "asset" << YAML::Value;
			Yaml::write(out, link->prefab);
			out << YAML::Key << "instance" << YAML::Value;
			Yaml::write(out, link->instance);
			out << YAML::Key << "source" << YAML::Value;
			Yaml::write(out, link->source);
			out << YAML::EndMap;
		}

		// Bileşenler (kayıt defteri sırasıyla; dosyalar arası fark sıradan doğmasın)
		out << YAML::Key << "components" << YAML::Value << YAML::BeginMap;
		for (const ComponentType& component : ComponentRegistry::getBuiltinTypes()) {
			if (!component.has(registry, handle))
				continue;
			const TypeInfo* type = findType(component.name);
			if (!type)
				continue;
			out << YAML::Key << std::string(component.name) << YAML::Value;
			ReflectionSerializer::write(out, *type, component.get(const_cast<entt::registry&>(registry), handle));
		}
		const UnresolvedDataComponent* unresolved = registry.try_get<UnresolvedDataComponent>(handle);
		if (unresolved) {
			for (const auto& [name, yaml] : unresolved->components) {
				if (const std::optional<YAML::Node> data = Yaml::loadString(yaml))
					out << YAML::Key << name << YAML::Value << *data;
			}
		}
		out << YAML::EndMap;

		// Behaviour'lar (eklenme sırasıyla)
		const ScriptComponent* scripts = registry.try_get<ScriptComponent>(handle);
		const bool hasScripts = (scripts && !scripts->scripts.empty()) || (unresolved && !unresolved->behaviours.empty());
		if (hasScripts) {
			out << YAML::Key << "behaviours" << YAML::Value << YAML::BeginSeq;
			if (scripts) {
				for (const ScriptInstance& instance : scripts->scripts) {
					if (!instance.pendingRemoval && instance.behaviour)
						writeBehaviour(out, instance);
				}
			}
			if (unresolved) {
				for (const std::string& yaml : unresolved->behaviours) {
					if (const std::optional<YAML::Node> data = Yaml::loadString(yaml))
						out << *data;
				}
			}
			out << YAML::EndSeq;
		}
		out << YAML::EndMap;
	}
}

namespace {
	bool isMemberOf(const entt::registry& registry, entt::entity entity, UUID instance) {
		const PrefabInstanceComponent* link = registry.try_get<PrefabInstanceComponent>(entity);
		return link && link->instance == instance;
	}

	void writeTree(YAML::Emitter& out, const Scene& scene, Entity entity);

	// Örneğin alt ağacındaki, örneğe ait olmayan (sonradan eklenmiş) entity'ler: kendi alt ağaçlarıyla.
	void writeAddedChildren(YAML::Emitter& out, const Scene& scene, Entity entity, UUID instance) {
		const entt::registry& registry = SceneHost::getRegistry(scene);
		for (const Entity child : entity.getChildren()) {
			if (isMemberOf(registry, SceneHost::getHandle(child), instance))
				writeAddedChildren(out, scene, child, instance);
			else
				writeTree(out, scene, child);
		}
	}

	// Sahne dosyasının bir alt ağacı: prefab örnekleri kayıt (id + prefab + override'lar) olarak, diğerleri düz.
	void writeTree(YAML::Emitter& out, const Scene& scene, Entity entity) {
		const entt::registry& registry = SceneHost::getRegistry(scene);
		const entt::entity handle = SceneHost::getHandle(entity);
		if (const MissingPrefabComponent* missing = registry.try_get<MissingPrefabComponent>(handle)) {
			// Bulunamayan prefab: kaydı olduğu gibi (parent'ı güncel), eklenmiş alt nesneleri ayrıca.
			if (const std::optional<YAML::Node> entry = Yaml::loadString(missing->yaml)) {
				YAML::Node node = YAML::Clone(*entry);
				if (const Entity parent = entity.getParent())
					node["parent"] = Yaml::formatUUID(parent.getID());
				else
					node.remove("parent");
				out << node;
			}
			for (const Entity child : entity.getChildren())
				writeTree(out, scene, child);
			return;
		}
		const PrefabInstanceComponent* link = registry.try_get<PrefabInstanceComponent>(handle);
		if (link && link->instance == entity.getID() && link->data) {
			out << YAML::BeginMap;
			out << YAML::Key << "id" << YAML::Value;
			Yaml::write(out, entity.getID());
			out << YAML::Key << "prefab" << YAML::Value;
			Yaml::write(out, link->prefab);
			if (const Entity parent = entity.getParent()) {
				out << YAML::Key << "parent" << YAML::Value;
				Yaml::write(out, parent.getID());
			}
			if (const YAML::Node overrides = PrefabUtility::getOverrides(entity); overrides && overrides.IsMap() && overrides.size() > 0)
				out << YAML::Key << "overrides" << YAML::Value << overrides;
			out << YAML::EndMap;
			writeAddedChildren(out, scene, entity, link->instance);
			return;
		}
		// Sıradan entity ya da kökü yazılmayan bir örneğin parçası (işaretiyle: geri yüklenince bağlantı kurulur).
		writeEntity(out, scene, entity, link != nullptr);
		for (const Entity child : entity.getChildren())
			writeTree(out, scene, child);
	}
}

// --- SceneSerializerInternal ---

void SceneSerializerInternal::remapIds(YAML::Node node, const std::unordered_map<std::string, std::string>& map) {
	if (node.IsScalar()) {
		if (const auto it = map.find(node.Scalar()); it != map.end())
			node = it->second;
	}
	else if (node.IsSequence()) {
		for (size_t i = 0; i < node.size(); ++i)
			remapIds(node[i], map);
	}
	else if (node.IsMap()) {
		for (auto it = node.begin(); it != node.end(); ++it)
			remapIds(it->second, map);
	}
}

YAML::Node SceneSerializerInternal::writeEntityNode(const Scene& scene, Entity entity, bool prefabMarker) {
	YAML::Emitter out;
	writeEntity(out, scene, entity, prefabMarker);
	return YAML::Load(out.c_str());
}

YAML::Node SceneSerializerInternal::writeSubtreeNodes(const Scene& scene, Entity root) {
	YAML::Emitter out;
	out << YAML::BeginSeq;
	std::vector<Entity> stack{ root };
	while (!stack.empty()) {
		const Entity entity = stack.back();
		stack.pop_back();
		writeEntity(out, scene, entity, false);
		const std::vector<Entity> children = entity.getChildren();
		stack.insert(stack.end(), children.rbegin(), children.rend());
	}
	out << YAML::EndSeq;
	return YAML::Load(out.c_str());
}

bool SceneSerializerInternal::readEntityList(Scene& scene, const YAML::Node& list, const ReadOptions& options, std::vector<Entity>* roots,
	std::vector<Entity>* created) {
	return readEntities(scene, list, options, roots, created);
}

void SceneSerializerInternal::applyEntityData(Scene& scene, Entity entity, const YAML::Node& node) {
	entt::registry& registry = SceneHost::getRegistry(scene);
	const entt::entity handle = SceneHost::getHandle(entity);
	// Yerleşik bileşenler: kayıtta olmayanlar silinir (Transform kalır), olanlar eklenir ve alanları okunur.
	const YAML::Node components = node["components"];
	for (const ComponentType& component : ComponentRegistry::getBuiltinTypes()) {
		const bool wanted = components && components.IsMap() && components[std::string(component.name)];
		if (!wanted && component.removable && component.has(registry, handle))
			component.remove(registry, handle);
	}
	std::vector<std::pair<std::string, std::string>> unknown;
	if (components && components.IsMap()) {
		for (const auto& entry : components) {
			std::string typeName;
			if (!Yaml::read(entry.first, typeName))
				continue;
			const ComponentType* component = ComponentRegistry::find(typeName);
			const TypeInfo* type = findType(typeName);
			if (!component || !type) {
				unknown.emplace_back(typeName, YAML::Dump(entry.second));
				continue;
			}
			void* object = component->has(registry, handle) ? component->get(registry, handle) : component->add(registry, handle);
			ReflectionSerializer::read(entry.second, *type, object, &scene);
		}
	}
	// Behaviour'lar: tip sırası aynıysa yerinde (nesneler korunur), değilse yeniden.
	std::vector<std::string> wantedTypes;
	const YAML::Node behaviours = node["behaviours"];
	if (behaviours && behaviours.IsSequence()) {
		for (const YAML::Node& script : behaviours) {
			std::string typeName;
			Yaml::readKey(script, "type", typeName);
			wantedTypes.push_back(typeName);
		}
	}
	std::vector<std::string> currentTypes;
	const size_t count = SceneHost::getBehaviourCount(entity);
	for (size_t i = 0; i < count; ++i) {
		const Catalyst::Detail::BehaviourType* type = SceneHost::getBehaviourType(entity, i);
		currentTypes.push_back(type ? type->name : std::string());
	}
	std::vector<std::string> unresolvedBehaviours;
	if (currentTypes == wantedTypes) {
		for (size_t i = 0; i < count; ++i) {
			Behaviour* behaviour = SceneHost::getBehaviour(entity, i);
			const YAML::Node script = behaviours[i];
			bool enabled = true;
			if (behaviour && Yaml::readKey(script, "enabled", enabled))
				behaviour->setEnabled(enabled);
			if (const TypeInfo* type = findBehaviourFields(wantedTypes[i]); behaviour && type && script["fields"])
				ReflectionSerializer::read(script["fields"], *type, behaviour, &scene);
		}
	}
	else {
		for (size_t i = count; i-- > 0;)
			SceneHost::removeBehaviour(entity, i);
		if (behaviours && behaviours.IsSequence()) {
			for (const YAML::Node& script : behaviours) {
				if (!readBehaviour(scene, entity, script))
					unresolvedBehaviours.push_back(YAML::Dump(script));
			}
		}
	}
	if (unknown.empty() && unresolvedBehaviours.empty()) {
		registry.remove<UnresolvedDataComponent>(handle);
	}
	else {
		UnresolvedDataComponent& unresolved = registry.get_or_emplace<UnresolvedDataComponent>(handle);
		unresolved.components = std::move(unknown);
		unresolved.behaviours = std::move(unresolvedBehaviours);
	}
}

// --- ReflectionSerializer ---

void ReflectionSerializer::write(YAML::Emitter& out, const TypeInfo& type, const void* object) {
	out << YAML::BeginMap;
	if (type.version > 1)
		out << YAML::Key << VersionKey << YAML::Value << type.version;
	for (const FieldInfo& field : type.fields) {
		out << YAML::Key << field.name << YAML::Value;
		const void* value = field.getAddress(object);
		if (field.kind == FieldKind::Array) {
			const size_t count = field.array.getSize(value);
			const bool flow = field.elementKind != FieldKind::String;
			if (flow)
				out << YAML::Flow;
			out << YAML::BeginSeq;
			for (size_t i = 0; i < count; ++i)
				writeValue(out, field.elementKind, field.array.getElementConst(value, i), field.elementSize, field.enumName);
			out << YAML::EndSeq;
		}
		else {
			writeValue(out, field.kind, value, field.size, field.enumName);
		}
	}
	out << YAML::EndMap;
}

void ReflectionSerializer::read(const YAML::Node& node, const TypeInfo& type, void* object, const Scene* scene) {
	if (!node.IsMap())
		return;
	YAML::Node data = YAML::Clone(node);
	migrate(data, type.name, readVersion(data), type.version);
	for (const FieldInfo& field : type.fields) {
		const YAML::Node value = data[field.name];
		if (!value)
			continue;
		void* address = field.getAddress(object);
		if (field.kind == FieldKind::Array) {
			if (!value.IsSequence())
				continue;
			field.array.resize(address, value.size());
			for (size_t i = 0; i < value.size(); ++i)
				readValue(value[i], field.elementKind, field.array.getElement(address, i), field.elementSize, field.enumName, scene);
		}
		else {
			readValue(value, field.kind, address, field.size, field.enumName, scene);
		}
		// Elle düzenlenmiş ya da eski bir dosyadaki geçersiz değer (ör. negatif ışık menzili) geçerli aralığa çekilir.
		clampToAttributes(field, address);
	}
}

// --- SceneSerializer ---

void SceneSerializer::registerMigration(std::string_view typeName, Migration migration) {
	MigrationRegistry& registry = migrations();
	std::lock_guard lock(registry.mutex);
	registry.migrations[std::string(typeName)].push_back(std::move(migration));
}

std::string SceneSerializer::serialize(const Scene& scene) {
	CATALYST_PROFILE_FUNCTION();
	YAML::Emitter out;
	out << YAML::Comment("Catalyst sahnesi");
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << FormatVersion;
	out << YAML::Key << "name" << YAML::Value << YAML::DoubleQuoted << scene.getName();
	if (const TypeInfo* environment = findType("Environment")) {
		out << YAML::Key << "environment" << YAML::Value;
		ReflectionSerializer::write(out, *environment, &scene.getEnvironment());
	}
	out << YAML::Key << "entities" << YAML::Value << YAML::BeginSeq;
	// Hiyerarşi sırasıyla (önce parent): yüklerken parent hep önce oluşur, kardeş sırası korunur. Prefab örnekleri kayıt
	// olarak (prefab + override'lar).
	for (const Entity root : scene.getRootEntities())
		writeTree(out, scene, root);
	out << YAML::EndSeq;
	out << YAML::EndMap;
	return out.c_str();
}

bool SceneSerializer::deserialize(Scene& scene, std::string_view text, std::string* error) {
	CATALYST_PROFILE_FUNCTION();
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return false;
	if (!root->IsMap()) {
		if (error)
			*error = "sahne dosyası bir YAML map'i değil";
		return false;
	}
	int64_t version = 0;
	Yaml::readKey(*root, "formatVersion", version);
	if (version > FormatVersion) {
		if (error)
			*error = std::format("sahne dosyası daha yeni bir sürümle kaydedilmiş ({} > {})", version, FormatVersion);
		return false;
	}
	std::string name;
	if (Yaml::readKey(*root, "name", name))
		scene.setName(name);
	if (const TypeInfo* environment = findType("Environment"); environment && (*root)["environment"])
		ReflectionSerializer::read((*root)["environment"], *environment, &scene.getEnvironment(), &scene);

	const YAML::Node entities = (*root)["entities"];
	if (!entities)
		return true;
	if (!entities.IsSequence()) {
		if (error)
			*error = "'entities' bir liste değil";
		return false;
	}

	return readEntities(scene, entities, {}, nullptr);
}

std::string SceneSerializer::serializeEntities(const Scene& scene, std::span<const Entity> roots) {
	YAML::Emitter out;
	out << YAML::BeginMap;
	out << YAML::Key << "formatVersion" << YAML::Value << FormatVersion;
	out << YAML::Key << "entities" << YAML::Value << YAML::BeginSeq;
	for (const Entity root : roots) {
		if (root && root.getScene() == &scene)
			writeTree(out, scene, root);
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;
	return out.c_str();
}

std::vector<Entity> SceneSerializer::deserializeEntities(Scene& scene, std::string_view text, const EntityReadOptions& options, std::string* error) {
	std::vector<Entity> roots;
	const std::optional<YAML::Node> root = Yaml::loadString(text, error);
	if (!root)
		return roots;
	const YAML::Node entities = root->IsMap() ? (*root)["entities"] : YAML::Node();
	if (!entities || !entities.IsSequence()) {
		if (error)
			*error = "entity listesi bulunamadı";
		return roots;
	}
	ReadOptions read;
	read.overrideRootParent = options.overrideParent;
	read.rootParent = options.parent;
	read.newIds = options.newIds;
	readEntities(scene, entities, read, &roots);
	return roots;
}

size_t SceneSerializer::detachBehaviours(Scene& scene, const std::function<bool(const Catalyst::Detail::BehaviourType&)>& predicate) {
	CATALYST_CORE_ASSERT(!SceneHost::isRunning(scene), "Behaviour'lar yalnızca düzenlenen (çalışmayan) sahnede ayrılabilir");
	entt::registry& registry = SceneHost::getRegistry(scene);
	std::vector<entt::entity> affected;
	for (const auto [handle, scripts] : registry.view<ScriptComponent>().each()) {
		const bool matches = std::any_of(scripts.scripts.begin(), scripts.scripts.end(), [&](const ScriptInstance& instance) {
			return instance.type && predicate(*instance.type);
		});
		if (matches)
			affected.push_back(handle);
	}
	for (const entt::entity handle : affected) {
		// Entity'nin bütün Behaviour'ları (eşleşmeyenler de: sıra korunsun), sahne dosyasındaki sırayla: önce çözülmüş
		// olanlar, sonra zaten çözülmemiş olanlar.
		std::vector<std::string> data;
		ScriptComponent& scripts = registry.get<ScriptComponent>(handle);
		for (const ScriptInstance& instance : scripts.scripts) {
			if (instance.pendingRemoval || !instance.behaviour)
				continue;
			YAML::Emitter out;
			writeBehaviour(out, instance);
			data.emplace_back(out.c_str());
		}
		UnresolvedDataComponent& unresolved = registry.get_or_emplace<UnresolvedDataComponent>(handle);
		data.insert(data.end(), std::make_move_iterator(unresolved.behaviours.begin()), std::make_move_iterator(unresolved.behaviours.end()));
		unresolved.behaviours = std::move(data);
		registry.remove<ScriptComponent>(handle);	// Behaviour nesneleri burada (modül hâlâ yüklüyken) yok edilir
	}
	return affected.size();
}

std::vector<std::string> SceneSerializer::getUnresolvedBehaviourTypes(const Scene& scene) {
	std::vector<std::string> names;
	const entt::registry& registry = SceneHost::getRegistry(scene);
	for (const auto [handle, unresolved] : registry.view<UnresolvedDataComponent>().each()) {
		for (const std::string& yaml : unresolved.behaviours) {
			std::string typeName;
			if (const std::optional<YAML::Node> node = Yaml::loadString(yaml))
				Yaml::readKey(*node, "type", typeName);
			if (!typeName.empty() && std::find(names.begin(), names.end(), typeName) == names.end())
				names.push_back(std::move(typeName));
		}
	}
	return names;
}

void SceneSerializer::setScriptsPending(bool pending) {
	s_scriptsPending = pending;
}

size_t SceneSerializer::resolveBehaviours(Scene& scene) {
	CATALYST_CORE_ASSERT(!SceneHost::isRunning(scene), "Behaviour'lar yalnızca düzenlenen (çalışmayan) sahnede çözülebilir");
	entt::registry& registry = SceneHost::getRegistry(scene);
	std::vector<entt::entity> candidates;
	for (const auto [handle, unresolved] : registry.view<UnresolvedDataComponent>().each()) {
		if (!unresolved.behaviours.empty())
			candidates.push_back(handle);
	}
	size_t resolved = 0;
	for (const entt::entity handle : candidates) {
		const Entity entity = SceneHost::makeEntity(scene, handle);
		std::vector<std::string> remaining;
		std::vector<std::string> pending = std::move(registry.get<UnresolvedDataComponent>(handle).behaviours);
		for (std::string& yaml : pending) {
			const std::optional<YAML::Node> node = Yaml::loadString(yaml);
			if (node && readBehaviour(scene, entity, *node))
				++resolved;
			else
				remaining.push_back(std::move(yaml));
		}
		UnresolvedDataComponent& unresolved = registry.get<UnresolvedDataComponent>(handle);
		unresolved.behaviours = std::move(remaining);
		if (unresolved.behaviours.empty() && unresolved.components.empty())
			registry.remove<UnresolvedDataComponent>(handle);
	}
	return resolved;
}

bool SceneSerializer::save(const Scene& scene, const std::filesystem::path& path, std::string* error) {
	return Yaml::writeFile(path, serialize(scene), error);
}

std::unique_ptr<Scene> SceneSerializer::load(const std::filesystem::path& path, std::string* error) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		if (error)
			*error = "dosya açılamadı";
		return nullptr;
	}
	std::ostringstream text;
	text << file.rdbuf();
	auto scene = std::make_unique<Scene>(PathText::toUtf8(path.stem()));
	if (!deserialize(*scene, text.str(), error))
		return nullptr;
	return scene;
}
