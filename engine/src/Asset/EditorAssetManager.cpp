#include "Asset/EditorAssetManager.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/FileSystem/PathText.h"
#include "Asset/MaterialFile.h"
#include "Asset/ModelImporter.h"
#include "Audio/AudioClipData.h"
#include "Catalyst/Scene/Animator.h"
#include "Catalyst/Scene/MeshRenderer.h"
#include "Catalyst/Scene/SkinnedMeshRenderer.h"
#include "Catalyst/Scene/Scene.h"
#include "Catalyst/Scene/Transform.h"
#include "Core/JobSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "GameUI/FontAtlas.h"
#include "Math/MathInterop.h"
#include "Renderer/Image.h"
#include "Renderer/TextureLoader.h"
#include "Scene/Prefab.h"
#include "RHI/RHIDevice.h"
#include "Serialization/Yaml.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

using namespace Catalyst;

namespace {
	float linearToSrgb(float value) {
		return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
	}

	Vector4 srgbColor(const glm::vec4& linear) {
		return { linearToSrgb(linear.r), linearToSrgb(linear.g), linearToSrgb(linear.b), linear.a };
	}

	std::optional<std::string> readTextFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return std::nullopt;
		std::ostringstream text;
		text << file.rdbuf();
		return text.str();
	}

	// glTF'in materyali Lit'in PBR parametrelerine birebir (renkler dosyada sRGB tutulur).
	void applyModelMaterial(const ModelMaterial& source, MaterialDefinition& definition) {
		definition.parameters["BaseColor"] = srgbColor(source.baseColorFactor);
		definition.parameters["EmissiveColor"] = srgbColor(glm::vec4(source.emissiveFactor, 1.0f));
		definition.parameters["EmissiveIntensity"] = Vector4(source.emissiveStrength, 0.0f, 0.0f, 0.0f);
		definition.parameters["Metallic"] = Vector4(source.metallicFactor, 0.0f, 0.0f, 0.0f);
		definition.parameters["Roughness"] = Vector4(source.roughnessFactor, 0.0f, 0.0f, 0.0f);
		definition.parameters["NormalScale"] = Vector4(source.normalScale, 0.0f, 0.0f, 0.0f);
		definition.parameters["OcclusionStrength"] = Vector4(source.occlusionStrength, 0.0f, 0.0f, 0.0f);
		definition.parameters["AlphaCutoff"] = Vector4(source.alphaCutoff, 0.0f, 0.0f, 0.0f);
		definition.alphaMode = source.alphaMode;
		definition.doubleSided = source.doubleSided;
	}
}

EditorAssetManager::EditorAssetManager(RHI::Device* device, JobSystem* jobs) : m_device(device), m_jobs(jobs) {
	createBuiltins();
}

EditorAssetManager::~EditorAssetManager() {
	// İşçilerdeki yüklemeler bu nesneye yazıyor: önce bitsinler.
	if (m_jobs)
		m_jobs->waitIdle();
	for (auto& [id, slot] : m_slots)
		destroySlotGpu(*slot);
	if (m_device)
		m_device->destroySampler(m_materialDefaults.sampler);
	if (AssetManager::getCurrent() == this)
		AssetManager::setCurrent(nullptr);
}

// --- Hazır asset'ler ---

void EditorAssetManager::addBuiltin(UUID id, AssetType type, std::string name) {
	AssetMetadata metadata;
	metadata.id = id;
	metadata.type = type;
	metadata.name = std::move(name);
	metadata.builtin = true;
	m_registry.add(std::move(metadata));
	getSlot(id).state = State::Loaded;
}

void EditorAssetManager::createBuiltins() {
	using namespace BuiltinAssets;
	addBuiltin(WhiteTexture, AssetType::Texture, "White");
	addBuiltin(BlackTexture, AssetType::Texture, "Black");
	addBuiltin(FlatNormalTexture, AssetType::Texture, "FlatNormal");
	addBuiltin(MissingTexture, AssetType::Texture, "Missing");
	addBuiltin(LoadingTexture, AssetType::Texture, "Loading");
	addBuiltin(CubeMesh, AssetType::Mesh, "Cube");
	addBuiltin(SphereMesh, AssetType::Mesh, "Sphere");
	addBuiltin(CapsuleMesh, AssetType::Mesh, "Capsule");
	addBuiltin(PlaneMesh, AssetType::Mesh, "Plane");
	addBuiltin(QuadMesh, AssetType::Mesh, "Quad");
	addBuiltin(LitShader, AssetType::Shader, "Lit");
	addBuiltin(DefaultMaterial, AssetType::Material, "Default");
	// Hazır yazı tipi ilk kullanıldığında yüklenir (atlası üretmek / önbellekten okumak zaman alır).
	addBuiltin(DefaultFont, AssetType::Font, "Inter");
	getSlot(DefaultFont).state = State::NotLoaded;
	// Fizik kopyaları (MeshCollider) GPU olmadan da: testler ve sunucu benzeri kullanımlar.
	getSlot(CubeMesh).collision = CollisionMesh::fromMeshData(Primitives::cube());
	getSlot(SphereMesh).collision = CollisionMesh::fromMeshData(Primitives::sphere());
	getSlot(CapsuleMesh).collision = CollisionMesh::fromMeshData(Primitives::capsule());
	getSlot(PlaneMesh).collision = CollisionMesh::fromMeshData(Primitives::plane(10.0f, 1, 1.0f));
	getSlot(QuadMesh).collision = CollisionMesh::fromMeshData(Primitives::quad());
	if (!m_device) {
		getSlot(DefaultMaterial).material = std::make_unique<MaterialData>();
		return;
	}
	RHI::Device& device = *m_device;

	const auto texture = [&](UUID id, const Image& image, ColorSpace colorSpace, const char* name) {
		Slot& slot = getSlot(id);
		slot.texture = { TextureLoader::create(device, image, colorSpace, std::format("Builtin.{}", name), false), image.width, image.height };
	};
	texture(WhiteTexture, Image::createSolid(1, 1, { 255, 255, 255, 255 }), ColorSpace::SRGB, "White");
	texture(BlackTexture, Image::createSolid(1, 1, { 0, 0, 0, 255 }), ColorSpace::SRGB, "Black");
	texture(FlatNormalTexture, Image::createSolid(1, 1, { 128, 128, 255, 255 }), ColorSpace::Linear, "FlatNormal");
	texture(MissingTexture, TextureLoader::createMissingImage(), ColorSpace::SRGB, "Missing");
	texture(LoadingTexture, Image::createSolid(1, 1, { 150, 150, 150, 255 }), ColorSpace::SRGB, "Loading");

	getSlot(CubeMesh).mesh = GpuMesh::create(device, Primitives::cube(), "Builtin.Cube");
	getSlot(SphereMesh).mesh = GpuMesh::create(device, Primitives::sphere(), "Builtin.Sphere");
	getSlot(CapsuleMesh).mesh = GpuMesh::create(device, Primitives::capsule(), "Builtin.Capsule");
	getSlot(PlaneMesh).mesh = GpuMesh::create(device, Primitives::plane(10.0f, 1, 1.0f), "Builtin.Plane");
	getSlot(QuadMesh).mesh = GpuMesh::create(device, Primitives::quad(), "Builtin.Quad");

	getSlot(LitShader).shader = device.createShader({ .path = "engine://shaders/Lit.hlsl", .debugName = "Lit" });

	m_materialDefaults.white = getSlot(WhiteTexture).texture.texture;
	m_materialDefaults.flatNormal = getSlot(FlatNormalTexture).texture.texture;
	m_materialDefaults.sampler = device.createSampler({ .maxAnisotropy = 8.0f, .debugName = "Material" });

	Slot& material = getSlot(DefaultMaterial);
	material.material = std::make_unique<MaterialData>();
	material.material->definition.parameters["Roughness"] = Vector4(0.6f, 0.0f, 0.0f, 0.0f);
	buildMaterial(DefaultMaterial);
}

// --- Proje ---

void EditorAssetManager::openProject(const std::filesystem::path& assetRoot, const std::filesystem::path& libraryDirectory) {
	m_libraryDirectory = libraryDirectory;
	m_registry.scan(assetRoot);
	++m_generation;
}

std::filesystem::path EditorAssetManager::getCachePath(UUID id, std::string_view extension) const {
	return m_libraryDirectory.empty() ? std::filesystem::path() : m_libraryDirectory / "Imported" / (Yaml::formatUUID(id) + std::string(extension));
}

const AssetMetadata* EditorAssetManager::getMetadata(UUID id) const {
	return m_registry.get(id);
}

UUID EditorAssetManager::findByPath(std::string_view path) const {
	const AssetMetadata* metadata = m_registry.findByPath(path);
	return metadata ? metadata->id : UUID::invalid();
}

std::vector<const AssetMetadata*> EditorAssetManager::getAssets() const {
	return m_registry.getAll();
}

EditorAssetManager::Slot& EditorAssetManager::getSlot(UUID id) {
	std::unique_ptr<Slot>& slot = m_slots[id];
	if (!slot)
		slot = std::make_unique<Slot>();
	return *slot;
}

const EditorAssetManager::Slot* EditorAssetManager::findSlot(UUID id) const {
	const auto it = m_slots.find(id);
	return it != m_slots.end() ? it->second.get() : nullptr;
}

// --- Yükleme ---

void EditorAssetManager::requestLoad(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata) {
		getSlot(id).state = State::Failed;
		return;
	}
	if (metadata->parent.isValid()) {
		// Alt asset: modeli yüklenince dolar.
		requestLoad(metadata->parent);
		return;
	}
	Slot& slot = getSlot(id);
	if (slot.state != State::NotLoaded)
		return;
	if (metadata->missing) {
		slot.state = State::Failed;
		return;
	}
	switch (metadata->type) {
	case AssetType::Texture:
	case AssetType::Model:
	case AssetType::AudioClip:
	case AssetType::Font:
		startFileLoad(id, *metadata);
		break;
	case AssetType::Material:
		loadMaterialFile(id);
		break;
	case AssetType::Shader:
		if (m_device)
			slot.shader = m_device->createShader({ .path = m_registry.getAbsolutePath(*metadata).string(), .debugName = metadata->name });
		slot.state = State::Loaded;
		++m_generation;
		break;
	default:
		slot.state = State::Failed;
		break;
	}
}

void EditorAssetManager::startFileLoad(UUID id, const AssetMetadata& metadata) {
	Slot& slot = getSlot(id);
	// Yeniden yükleme (dosya değişti): eski GPU nesnesi yenisi hazır olana kadar kullanılmaya devam eder.
	if (slot.state != State::Loaded)
		slot.state = State::Loading;
	const uint64_t token = slot.loadToken = m_nextToken++;
	const AssetType type = metadata.type;
	// Hazır yazı tipinin dosyası motorun kendi asset'lerinde.
	const std::filesystem::path source = metadata.builtin && type == AssetType::Font ? FileSystem::resolve("engine://fonts/Inter.ttf")
		: m_registry.getAbsolutePath(metadata);
	const std::filesystem::path cache = getCachePath(id, type == AssetType::Font ? ".cfont" : ".cmodel");
	const AudioLoadType audioLoadType = metadata.audio.loadType;
	const float fontWeight = metadata.font.weight;
	auto job = [this, id, token, type, source, cache, audioLoadType, fontWeight] {
		LoadResult result;
		result.id = id;
		result.token = token;
		result.type = type;
		if (type == AssetType::Texture) {
			result.image = Image::loadFromFile(source, &result.error);
		}
		else if (type == AssetType::AudioClip) {
			std::ifstream file(source, std::ios::binary);
			if (file)
				result.audio = AudioClipData::decode(std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()), audioLoadType, &result.error);
			else
				result.error = "dosya açılamadı";
		}
		else if (type == AssetType::Font) {
			result.font = FontAtlas::import(source, cache, &result.error, nullptr, fontWeight);
		}
		else {
			result.model = ModelImporter::import(source, cache, &result.error);
		}
		std::lock_guard lock(m_resultsMutex);
		m_results.push_back(std::move(result));
	};
	++m_pendingJobs;
	if (m_jobs)
		m_jobs->submit(std::move(job));
	else
		job();
}

void EditorAssetManager::processResults() {
	std::vector<LoadResult> results;
	{
		std::lock_guard lock(m_resultsMutex);
		results.swap(m_results);
	}
	for (LoadResult& result : results) {
		--m_pendingJobs;
		if (getSlot(result.id).loadToken != result.token)
			continue;	// yerine daha yeni bir yükleme başladı
		if (result.type == AssetType::Texture)
			finishTexture(result);
		else if (result.type == AssetType::AudioClip)
			finishAudio(result);
		else if (result.type == AssetType::Font)
			finishFont(result);
		else
			finishModel(result);
	}
}

void EditorAssetManager::update() {
	CATALYST_PROFILE_FUNCTION();
	processResults();
}

void EditorAssetManager::waitForLoads() {
	CATALYST_PROFILE_FUNCTION();
	// Bir yüklemenin sonucu yenilerini başlatabilir (materyal -> texture): hiçbiri kalmayana kadar.
	for (int guard = 0; guard < 64 && m_pendingJobs > 0; ++guard) {
		if (m_jobs)
			m_jobs->waitIdle();
		processResults();
	}
}

void EditorAssetManager::finishTexture(LoadResult& result) {
	Slot& slot = getSlot(result.id);
	const AssetMetadata* metadata = m_registry.get(result.id);
	if (!result.image || !metadata) {
		CATALYST_CORE_ERROR("Texture yüklenemedi ({0}): {1}", metadata ? metadata->path : Yaml::formatUUID(result.id), result.error);
		if (slot.state != State::Loaded)
			slot.state = State::Failed;
		rebuildMaterialsUsing(result.id);
		++m_generation;
		return;
	}
	if (m_device) {
		const RHI::TextureHandle previous = slot.texture.texture;
		slot.texture.texture = TextureLoader::create(*m_device, *result.image, metadata->texture.sRGB ? ColorSpace::SRGB : ColorSpace::Linear, metadata->path,
			metadata->texture.generateMips, RHI::RecreatePolicy::OwnerReuploads);
		slot.texture.width = result.image->width;
		slot.texture.height = result.image->height;
		slot.state = State::Loaded;
		rebuildMaterialsUsing(result.id);
		m_device->destroyTexture(previous);	// ertelenmiş: GPU'nun kullanımı bitince
	}
	else {
		slot.texture.width = result.image->width;
		slot.texture.height = result.image->height;
	}
	slot.state = State::Loaded;
	++m_generation;
	CATALYST_CORE_TRACE("Texture yüklendi: {0} ({1}x{2})", metadata->path, result.image->width, result.image->height);
}

void EditorAssetManager::finishAudio(LoadResult& result) {
	Slot& slot = getSlot(result.id);
	const AssetMetadata* metadata = m_registry.get(result.id);
	if (!result.audio || !metadata) {
		CATALYST_CORE_ERROR("Ses dosyası yüklenemedi ({0}): {1}", metadata ? metadata->path : Yaml::formatUUID(result.id), result.error);
		if (slot.state != State::Loaded)
			slot.state = State::Failed;
		++m_generation;
		return;
	}
	// Yeniden yüklemede eski veri, onu çalan sesler bitene kadar yaşar (paylaşılan işaretçi).
	slot.audio = std::move(result.audio);
	slot.state = State::Loaded;
	++m_generation;
	CATALYST_CORE_TRACE("Ses yüklendi: {0} ({1:.2f} sn, {2} kanal, {3} Hz{4})", metadata->path, slot.audio->getLength(), slot.audio->channels,
		slot.audio->sampleRate, slot.audio->compressed ? ", sıkıştırılmış" : "");
}

void EditorAssetManager::finishFont(LoadResult& result) {
	Slot& slot = getSlot(result.id);
	const AssetMetadata* metadata = m_registry.get(result.id);
	const std::string name = metadata ? (metadata->path.empty() ? metadata->name : metadata->path) : Yaml::formatUUID(result.id);
	if (!result.font || !metadata) {
		CATALYST_CORE_ERROR("Yazı tipi yüklenemedi ({0}): {1}", name, result.error);
		if (slot.state != State::Loaded)
			slot.state = State::Failed;
		++m_generation;
		return;
	}
	const FontData& font = *result.font;
	if (m_device) {
		// Atlas küçük ve kodda üretiliyor: cihaz yeniden kurulunca RHI kendi kopyasından geri yükler.
		const RHI::TextureHandle previous = slot.font.texture;
		slot.font.texture = m_device->createTexture({
			.width = font.atlasWidth,
			.height = font.atlasHeight,
			.format = RHI::Format::R8G8B8A8_UNorm,
			.usage = RHI::TextureUsage::Sampled,
			.debugName = std::format("Font.{}", metadata->name),
		}, std::as_bytes(std::span(font.pixels)));
		m_device->destroyTexture(previous);	// ertelenmiş: GPU'nun kullanımı bitince
	}
	slot.font.data = std::move(result.font);
	slot.state = State::Loaded;
	++m_generation;
	CATALYST_CORE_TRACE("Yazı tipi yüklendi: {0} ({1} harf, atlas {2}x{3})", name, font.glyphs.size(), font.atlasWidth, font.atlasHeight);
}

void EditorAssetManager::finishModel(LoadResult& result) {
	CATALYST_PROFILE_FUNCTION();
	const UUID id = result.id;
	Slot& slot = getSlot(id);
	AssetMetadata* metadata = m_registry.getMutable(id);
	if (!result.model || !metadata) {
		CATALYST_CORE_ERROR("Model yüklenemedi ({0}): {1}", metadata ? metadata->path : Yaml::formatUUID(id), result.error);
		if (slot.state != State::Loaded)
			slot.state = State::Failed;
		++m_generation;
		return;
	}
	ModelData& data = *result.model;
	const std::string modelName = PathText::toUtf8(PathText::fromUtf8(metadata->path).stem());

	// Alt asset'ler: mesh'ler, materyaller ve materyallerin kullandığı texture'lar (görüntü + renk uzayı başına bir tane).
	std::vector<SubAssetInfo> subAssets;
	for (uint32_t i = 0; i < data.meshes.size(); ++i)
		subAssets.push_back({ makeSubAssetID(id, AssetType::Mesh, i), AssetType::Mesh, i < data.meshNames.size() ? data.meshNames[i] : std::format("Mesh {}", i), i });
	std::map<uint32_t, UUID> textures;	// görüntü * 2 + linear -> kimlik
	const auto useTexture = [&](int image, bool linear) {
		if (image < 0 || static_cast<size_t>(image) >= data.images.size())
			return UUID::invalid();
		const uint32_t index = static_cast<uint32_t>(image) * 2 + (linear ? 1u : 0u);
		if (const auto it = textures.find(index); it != textures.end())
			return it->second;
		const UUID texture = makeSubAssetID(id, AssetType::Texture, index);
		textures[index] = texture;
		const std::string& imageName = data.imageNames[static_cast<size_t>(image)];
		subAssets.push_back({ texture, AssetType::Texture, linear ? imageName + " (linear)" : imageName, index });
		return texture;
	};
	std::vector<MaterialDefinition> definitions;
	for (uint32_t i = 0; i < data.materials.size(); ++i) {
		const ModelMaterial& source = data.materials[i];
		MaterialDefinition definition;
		applyModelMaterial(source, definition);
		if (const UUID albedo = useTexture(source.baseColorImage, false); albedo.isValid())
			definition.textures["AlbedoMap"] = albedo;
		if (const UUID normal = useTexture(source.normalImage, true); normal.isValid())
			definition.textures["NormalMap"] = normal;
		if (const UUID emissive = useTexture(source.emissiveImage, false); emissive.isValid())
			definition.textures["EmissiveMap"] = emissive;
		if (const UUID metallicRoughness = useTexture(source.metallicRoughnessImage, true); metallicRoughness.isValid())
			definition.textures["MetallicRoughnessMap"] = metallicRoughness;
		if (const UUID occlusion = useTexture(source.occlusionImage, true); occlusion.isValid())
			definition.textures["OcclusionMap"] = occlusion;
		definitions.push_back(std::move(definition));
		subAssets.push_back({ makeSubAssetID(id, AssetType::Material, i), AssetType::Material, source.name.empty() ? std::format("Material {}", i) : source.name, i });
	}
	for (uint32_t i = 0; i < data.animations.size(); ++i)
		subAssets.push_back({ makeSubAssetID(id, AssetType::AnimationClip, i), AssetType::AnimationClip, data.animations[i].name, i });

	// Alt asset listesi değiştiyse (ilk import ya da model değişti) .meta'ya yazılır: sahneler bu kimliklere bağlı.
	const bool sameSubAssets = metadata->subAssets.size() == subAssets.size()
		&& std::equal(subAssets.begin(), subAssets.end(), metadata->subAssets.begin(), [](const SubAssetInfo& a, const SubAssetInfo& b) {
			return a.id == b.id && a.type == b.type && a.name == b.name && a.index == b.index;
		});
	if (!sameSubAssets) {
		metadata->subAssets = subAssets;
		m_registry.writeMeta(*metadata);
	}
	for (const SubAssetInfo& sub : subAssets) {
		AssetMetadata child;
		child.id = sub.id;
		child.type = sub.type;
		child.name = sub.name;
		child.path = metadata->path;
		child.parent = id;
		child.subIndex = sub.index;
		m_registry.add(std::move(child));
	}

	// Mesh'lerin fizik kopyaları (MeshCollider; yeniden yüklemede yenisi, fizik değişikliği görüp gövdeyi yeniden kurar),
	// skin'lerin eklemleri ve animasyon klipleri: GPU'dan bağımsız.
	for (const SubAssetInfo& sub : subAssets) {
		if (sub.type == AssetType::Mesh && sub.index < data.meshes.size()) {
			Slot& child = getSlot(sub.id);
			child.collision = CollisionMesh::fromMeshData(data.meshes[sub.index]);
			child.skin = MeshSkin::fromMeshData(data.meshes[sub.index]);
		}
		else if (sub.type == AssetType::AnimationClip && sub.index < data.animations.size()) {
			Slot& child = getSlot(sub.id);
			child.animation = std::make_shared<const AnimationClipData>(data.animations[sub.index]);
			child.state = State::Loaded;
		}
	}

	// GPU nesneleri (yeniden yüklemede eskiler önce bırakılır; kimlikler aynı kalır).
	if (m_device) {
		RHI::Device& device = *m_device;
		for (const SubAssetInfo& sub : subAssets) {
			Slot& child = getSlot(sub.id);
			if (sub.type == AssetType::Texture) {
				const Image& image = data.images[sub.index / 2];
				const RHI::TextureHandle previous = child.texture.texture;
				child.texture = {};
				if (image.isValid()) {
					child.texture = { TextureLoader::create(device, image, (sub.index & 1) ? ColorSpace::Linear : ColorSpace::SRGB,
						std::format("{}/{}", modelName, sub.name), true, RHI::RecreatePolicy::OwnerReuploads), image.width, image.height };
					child.state = State::Loaded;
				}
				else {
					child.state = State::Failed;
				}
				device.destroyTexture(previous);
			}
			else if (sub.type == AssetType::Mesh) {
				child.mesh.destroy(device);
				child.mesh = GpuMesh::create(device, data.meshes[sub.index], std::format("{}.Mesh{}", modelName, sub.index), RHI::RecreatePolicy::OwnerReuploads);
				child.state = State::Loaded;
			}
		}
		for (const SubAssetInfo& sub : subAssets) {
			if (sub.type != AssetType::Material)
				continue;
			Slot& child = getSlot(sub.id);
			if (!child.material)
				child.material = std::make_unique<MaterialData>();
			child.material->definition = definitions[sub.index];
			child.state = State::Loaded;
			buildMaterial(sub.id);
		}
	}

	auto model = std::make_unique<ModelAsset>();
	model->name = modelName;
	for (const SubAssetInfo& sub : subAssets) {
		if (sub.type == AssetType::Mesh)
			model->meshes.push_back(sub.id);
	}
	for (const SubAssetInfo& sub : subAssets) {
		if (sub.type == AssetType::Material)
			model->materials.push_back(sub.id);
		else if (sub.type == AssetType::AnimationClip)
			model->animations.push_back(sub.id);
	}
	for (const MeshData& mesh : data.meshes) {
		std::vector<uint32_t>& slots = model->meshMaterials.emplace_back();
		for (const Submesh& submesh : mesh.submeshes)
			slots.push_back(submesh.materialIndex);
	}
	model->instances = std::move(data.instances);
	model->nodes = std::move(data.nodes);
	model->skins = std::move(data.skins);
	model->bounds = data.bounds;
	slot.model = std::move(model);
	slot.state = State::Loaded;
	++m_generation;
}

bool EditorAssetManager::loadMaterialFile(UUID id) {
	Slot& slot = getSlot(id);
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata)
		return false;
	const std::optional<std::string> text = readTextFile(m_registry.getAbsolutePath(*metadata));
	MaterialDefinition definition;
	std::string error;
	if (!text || !MaterialFile::parse(*text, definition, &error)) {
		CATALYST_CORE_ERROR("Materyal okunamadı ({0}): {1}", metadata->path, text ? error : "dosya açılamadı");
		if (slot.state != State::Loaded)
			slot.state = State::Failed;
		return false;
	}
	if (!slot.material)
		slot.material = std::make_unique<MaterialData>();
	slot.material->definition = std::move(definition);
	slot.state = State::Loaded;
	buildMaterial(id);
	return true;
}

RHI::TextureHandle EditorAssetManager::resolveTexture(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Texture)
		return getSlot(BuiltinAssets::MissingTexture).texture.texture;
	if (const TextureAsset* texture = getTexture(id); texture && texture->texture.isValid())
		return texture->texture;
	return isLoading(id) ? getSlot(BuiltinAssets::LoadingTexture).texture.texture : getSlot(BuiltinAssets::MissingTexture).texture.texture;
}

void EditorAssetManager::forgetMaterialDependencies(UUID material) {
	for (auto& [texture, users] : m_textureUsers)
		users.erase(material);
}

void EditorAssetManager::buildMaterial(UUID id) {
	Slot& slot = getSlot(id);
	if (!slot.material || !m_device)
		return;
	MaterialData& material = *slot.material;
	RHI::ShaderHandle shader = getShader(material.definition.shader);
	if (!shader.isValid())
		shader = getShader(BuiltinAssets::LitShader);
	const RHI::ShaderReflection* reflection = m_device->getShaderReflection(shader);
	material.layout = reflection ? MaterialLayout::fromReflection(*reflection) : MaterialLayout{};

	forgetMaterialDependencies(id);
	for (const auto& [name, texture] : material.definition.textures) {
		if (texture.isValid())
			m_textureUsers[texture].insert(id);
	}
	const AssetMetadata* metadata = m_registry.get(id);
	material.gpu.build(*m_device, shader, material.layout, material.definition, [this](UUID texture) { return resolveTexture(texture); },
		m_materialDefaults, metadata ? metadata->name : "Material");
	++m_generation;
}

void EditorAssetManager::rebuildMaterialsUsing(UUID texture) {
	const auto it = m_textureUsers.find(texture);
	if (it == m_textureUsers.end())
		return;
	const std::vector<UUID> materials(it->second.begin(), it->second.end());
	for (UUID material : materials) {
		const Slot* slot = findSlot(material);
		if (slot && slot->state == State::Loaded && slot->material)
			buildMaterial(material);
	}
}

void EditorAssetManager::destroySlotGpu(Slot& slot) {
	if (!m_device)
		return;
	if (slot.material)
		slot.material->gpu.destroy(*m_device);
	slot.mesh.destroy(*m_device);
	m_device->destroyTexture(slot.texture.texture);
	m_device->destroyTexture(slot.font.texture);
	m_device->destroyShader(slot.shader);
	slot.font.texture = {};
	slot.texture = {};
	slot.shader = {};
}

// --- Erişim ---

// Renderer bunları her frame, her entity için çağırır: yüklü asset'in sık yolu tek bir arama. Yalnızca yüklenmemiş
// (ya da yüklenemeyen) asset'ler registry'ye bakar ve yükleme başlatır.
const TextureAsset* EditorAssetManager::getTexture(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->state == State::Loaded && slot->texture.texture.isValid())
		return &slot->texture;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Texture)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded ? &slot->texture : nullptr;
}

const GpuMesh* EditorAssetManager::getMesh(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->state == State::Loaded && slot->mesh.isValid())
		return &slot->mesh;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Mesh)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded && slot->mesh.isValid() ? &slot->mesh : nullptr;
}

std::shared_ptr<const CollisionMesh> EditorAssetManager::getCollisionMesh(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->collision)
		return slot->collision;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Mesh)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot ? slot->collision : nullptr;
}

std::shared_ptr<const MeshSkin> EditorAssetManager::getMeshSkin(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->skin)
		return slot->skin;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Mesh)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot ? slot->skin : nullptr;
}

std::shared_ptr<const AnimationClipData> EditorAssetManager::getAnimationClip(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->animation)
		return slot->animation;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::AnimationClip)
		return nullptr;
	requestLoad(id);	// alt asset: modeli yükler
	const Slot* slot = findSlot(id);
	return slot ? slot->animation : nullptr;
}

std::shared_ptr<const PrefabData> EditorAssetManager::getPrefab(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->prefab)
		return slot->prefab;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Prefab || !metadata->hasFile() || metadata->missing)
		return nullptr;
	if (const Slot* slot = findSlot(id); slot && slot->state == State::Failed)
		return nullptr;	// okunamadı: dosya değişince yeniden denenir
	return loadPrefabFile(id);
}

std::shared_ptr<const PrefabData> EditorAssetManager::loadPrefabFile(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || m_prefabsLoading.contains(id))
		return nullptr;
	const std::optional<std::string> text = readTextFile(m_registry.getAbsolutePath(*metadata));
	// Yüklenirken (ve bağımlıları yeniden yüklenirken) tekrar istenirse döngü: kendini içeren prefab'lar.
	m_prefabsLoading.insert(id);
	struct LoadingGuard {
		std::unordered_set<UUID>& set;
		UUID id;
		~LoadingGuard() { set.erase(id); }
	} loadingGuard{ m_prefabsLoading, id };
	std::string error;
	std::shared_ptr<const PrefabData> data = text ? PrefabData::parse(id, *text, this, &error) : nullptr;
	Slot& slot = getSlot(id);
	if (!data) {
		CATALYST_CORE_ERROR("Prefab okunamadı ({0}): {1}", metadata->path, text ? error : "dosya açılamadı");
		slot.state = State::Failed;
		slot.prefab.reset();
		return nullptr;
	}
	slot.prefab = data;
	slot.state = State::Loaded;
	for (const UUID dependency : data->dependencies) {
		if (dependency != id)
			m_prefabUsers[dependency].insert(id);
	}
	++m_generation;
	// Bu prefab'ın örneğini içeren yüklü prefab'lar (düz listeleri bunu içeriyor)
	if (const auto users = m_prefabUsers.find(id); users != m_prefabUsers.end()) {
		const std::vector<UUID> dependents(users->second.begin(), users->second.end());
		for (const UUID user : dependents) {
			if (const Slot* userSlot = findSlot(user); userSlot && userSlot->prefab && !m_prefabsLoading.contains(user))
				loadPrefabFile(user);
		}
	}
	return data;
}

const FontAsset* EditorAssetManager::getFont(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->state == State::Loaded && slot->font.data)
		return &slot->font;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Font)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded && slot->font.data ? &slot->font : nullptr;
}

std::shared_ptr<const AudioClipData> EditorAssetManager::getAudioClip(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->audio)
		return slot->audio;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::AudioClip)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot ? slot->audio : nullptr;
}

UUID EditorAssetManager::createAudioClip(std::shared_ptr<const AudioClipData> data, std::string_view name) {
	if (!data)
		return UUID::invalid();
	AssetMetadata metadata;
	metadata.id = UUID();
	metadata.type = AssetType::AudioClip;
	metadata.name = name;
	metadata.memoryOnly = true;
	const UUID id = metadata.id;
	m_registry.add(std::move(metadata));
	Slot& slot = getSlot(id);
	slot.audio = std::move(data);
	slot.state = State::Loaded;
	++m_generation;
	return id;
}

UUID EditorAssetManager::createPrefab(std::string_view text, std::string_view name) {
	AssetMetadata metadata;
	metadata.id = UUID();
	metadata.type = AssetType::Prefab;
	metadata.name = name;
	metadata.memoryOnly = true;
	const UUID id = metadata.id;
	m_registry.add(std::move(metadata));
	std::string error;
	std::shared_ptr<const PrefabData> data = PrefabData::parse(id, text, this, &error);
	if (!data) {
		CATALYST_CORE_ERROR("Prefab oluşturulamadı ({0}): {1}", name, error);
		return UUID::invalid();
	}
	Slot& slot = getSlot(id);
	slot.prefab = std::move(data);
	slot.state = State::Loaded;
	++m_generation;
	return id;
}

const GpuMaterial* EditorAssetManager::getMaterial(UUID id) {
	if (const Slot* slot = findSlot(id); slot && slot->state == State::Loaded && slot->material && slot->material->gpu.isValid())
		return &slot->material->gpu;
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Material)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded && slot->material && slot->material->gpu.isValid() ? &slot->material->gpu : nullptr;
}

const ModelAsset* EditorAssetManager::getModel(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Model)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded ? slot->model.get() : nullptr;
}

RHI::ShaderHandle EditorAssetManager::getShader(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Shader)
		return {};
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot ? slot->shader : RHI::ShaderHandle{};
}

bool EditorAssetManager::isLoading(UUID id) const {
	const AssetMetadata* metadata = m_registry.get(id);
	if (metadata && metadata->parent.isValid())
		return isLoading(metadata->parent);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loading;
}

// --- Materyal düzenleme ---

const MaterialDefinition* EditorAssetManager::getMaterialDefinition(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	if (!metadata || metadata->type != AssetType::Material)
		return nullptr;
	requestLoad(id);
	const Slot* slot = findSlot(id);
	return slot && slot->state == State::Loaded && slot->material ? &slot->material->definition : nullptr;
}

const MaterialLayout* EditorAssetManager::getMaterialLayout(UUID id) {
	if (!getMaterialDefinition(id))
		return nullptr;
	return &findSlot(id)->material->layout;
}

void EditorAssetManager::setMaterialDefinition(UUID id, const MaterialDefinition& definition) {
	if (!getMaterialDefinition(id))
		return;
	MaterialData& material = *getSlot(id).material;
	if (material.definition == definition)
		return;
	material.definition = definition;
	buildMaterial(id);
}

bool EditorAssetManager::saveMaterial(UUID id) {
	const AssetMetadata* metadata = m_registry.get(id);
	const MaterialDefinition* definition = getMaterialDefinition(id);
	if (!metadata || !definition || !metadata->hasFile() || metadata->parent.isValid())
		return false;
	std::string error;
	const std::string text = MaterialFile::serialize(*definition, getMaterialLayout(id));
	if (!Yaml::writeFile(m_registry.getAbsolutePath(*metadata), text, &error)) {
		CATALYST_CORE_ERROR("Materyal kaydedilemedi ({0}): {1}", metadata->path, error);
		return false;
	}
	return true;
}

// --- Kodda oluşturulan asset'ler ---

UUID EditorAssetManager::createTexture(const Image& image, bool sRGB, std::string_view name) {
	AssetMetadata metadata;
	metadata.id = UUID();
	metadata.type = AssetType::Texture;
	metadata.name = name;
	metadata.memoryOnly = true;
	metadata.texture.sRGB = sRGB;
	const UUID id = metadata.id;
	m_registry.add(std::move(metadata));
	Slot& slot = getSlot(id);
	if (m_device)
		slot.texture.texture = TextureLoader::create(*m_device, image, sRGB ? ColorSpace::SRGB : ColorSpace::Linear, std::string(name));
	slot.texture.width = image.width;
	slot.texture.height = image.height;
	slot.state = State::Loaded;
	++m_generation;
	return id;
}

UUID EditorAssetManager::createMesh(const MeshData& data, std::string_view name) {
	AssetMetadata metadata;
	metadata.id = UUID();
	metadata.type = AssetType::Mesh;
	metadata.name = name;
	metadata.memoryOnly = true;
	const UUID id = metadata.id;
	m_registry.add(std::move(metadata));
	Slot& slot = getSlot(id);
	slot.collision = CollisionMesh::fromMeshData(data);
	if (m_device)
		slot.mesh = GpuMesh::create(*m_device, data, std::string(name));
	slot.state = State::Loaded;
	++m_generation;
	return id;
}

UUID EditorAssetManager::createMaterial(const MaterialDefinition& definition, std::string_view name) {
	AssetMetadata metadata;
	metadata.id = UUID();
	metadata.type = AssetType::Material;
	metadata.name = name;
	metadata.memoryOnly = true;
	const UUID id = metadata.id;
	m_registry.add(std::move(metadata));
	Slot& slot = getSlot(id);
	slot.material = std::make_unique<MaterialData>();
	slot.material->definition = definition;
	slot.state = State::Loaded;
	buildMaterial(id);
	return id;
}

// --- Cihaz, shader ve dosya değişiklikleri ---

void EditorAssetManager::onDeviceRecreated() {
	CATALYST_PROFILE_FUNCTION();
	if (!m_device)
		return;
	// Dosyadan gelen büyük veriler (OwnerReuploads) RHI'de kopyası tutulmadığı için kaynağından yeniden yüklenir; handle'lar
	// aynı kaldığı için materyaller ve sahneler etkilenmez. Hazır ve kodda oluşturulan asset'leri RHI kendisi geri getirdi.
	for (const auto& [id, slot] : m_slots) {
		const AssetMetadata* metadata = m_registry.get(id);
		if (slot->state != State::Loaded || !metadata || !metadata->hasFile() || metadata->parent.isValid())
			continue;
		const std::filesystem::path source = m_registry.getAbsolutePath(*metadata);
		if (metadata->type == AssetType::Texture) {
			if (const std::optional<Image> image = Image::loadFromFile(source); image && image->width == slot->texture.width && image->height == slot->texture.height)
				m_device->updateTexture(slot->texture.texture, image->pixels);
			else
				CATALYST_CORE_ERROR("Texture '{0}' yeniden yüklenemedi (dosya değişmiş ya da okunamadı).", metadata->path);
		}
		else if (metadata->type == AssetType::Model) {
			std::string error;
			const std::optional<ModelData> data = ModelImporter::import(source, getCachePath(id), &error);
			if (!data) {
				CATALYST_CORE_ERROR("Model '{0}' yeniden yüklenemedi: {1}", metadata->path, error);
				continue;
			}
			for (const SubAssetInfo& sub : metadata->subAssets) {
				const Slot* child = findSlot(sub.id);
				if (!child || child->state != State::Loaded)
					continue;
				if (sub.type == AssetType::Mesh && sub.index < data->meshes.size())
					child->mesh.upload(*m_device, data->meshes[sub.index]);
				else if (sub.type == AssetType::Texture && sub.index / 2 < data->images.size() && data->images[sub.index / 2].isValid())
					m_device->updateTexture(child->texture.texture, data->images[sub.index / 2].pixels);
			}
		}
	}
}

void EditorAssetManager::onShadersReloaded(std::span<const RHI::ShaderHandle> shaders) {
	// Shader değişti: materyal arayüzü (parametreler, texture yuvaları) yeniden okunur, değerler isimleriyle korunur.
	std::vector<UUID> affected;
	for (const auto& [id, slot] : m_slots) {
		if (slot->state == State::Loaded && slot->material && std::find(shaders.begin(), shaders.end(), slot->material->gpu.getShader()) != shaders.end())
			affected.push_back(id);
	}
	// Arayüz farkı (eklenen/kaldırılan parametre ve texture'lar) her shader için bir kez yazılır.
	const auto names = [](const MaterialLayout& layout) {
		std::vector<std::string> result;
		for (const MaterialParameterInfo& parameter : layout.parameters)
			result.push_back(parameter.name);
		for (const MaterialTextureInfo& texture : layout.textures)
			result.push_back(texture.name);
		std::sort(result.begin(), result.end());
		return result;
	};
	std::vector<RHI::ShaderHandle> reported;
	for (UUID id : affected) {
		MaterialData& material = *getSlot(id).material;
		const std::vector<std::string> before = names(material.layout);
		buildMaterial(id);
		const RHI::ShaderHandle shader = material.gpu.getShader();
		if (std::find(reported.begin(), reported.end(), shader) != reported.end())
			continue;
		reported.push_back(shader);
		const std::vector<std::string> after = names(material.layout);
		std::vector<std::string> added, removed;
		std::set_difference(after.begin(), after.end(), before.begin(), before.end(), std::back_inserter(added));
		std::set_difference(before.begin(), before.end(), after.begin(), after.end(), std::back_inserter(removed));
		const auto join = [](const std::vector<std::string>& list) {
			std::string text;
			for (const std::string& name : list)
				text += (text.empty() ? "" : ", ") + name;
			return text;
		};
		if (!added.empty())
			CATALYST_CORE_INFO("Materyal arayüzüne eklendi: {0}", join(added));
		if (!removed.empty())
			CATALYST_CORE_INFO("Materyal arayüzünden kaldırıldı: {0}", join(removed));
	}
	if (!affected.empty())
		CATALYST_CORE_INFO("Shader değişti: {0} materyal güncellendi.", affected.size());
}

void EditorAssetManager::onFilesChanged(std::span<const FileChange> changes) {
	CATALYST_PROFILE_FUNCTION();
	std::vector<UUID> reload;
	bool rescan = false;
	for (const FileChange& change : changes) {
		std::filesystem::path path = change.path;
		const bool isMeta = path.extension() == AssetRegistry::MetaExtension;
		if (isMeta)
			path.replace_extension();	// "x.png.meta" -> "x.png": import ayarları değişti
		if (assetTypeFromExtension(path.extension().string()) == AssetType::None) {
			// Bir klasör taşındı, adı değişti ya da silindi: içindeki asset'lerin yolları değişti (izleyici yalnızca
			// klasörü bildirir). Registry yeniden taranır; kimlikler .meta'lardan korunur.
			std::error_code ec;
			const bool moved = change.action == FileChange::Action::Added || change.action == FileChange::Action::Renamed;
			if (!isMeta && (change.action == FileChange::Action::Removed || (moved && std::filesystem::is_directory(change.path, ec))))
				rescan = true;
			continue;
		}
		switch (change.action) {
		case FileChange::Action::Removed:
			if (!isMeta)
				m_registry.onFileRemoved(path);
			break;
		case FileChange::Action::Renamed:
			if (!isMeta)
				m_registry.onFileRemoved(change.oldPath);
			[[fallthrough]];
		case FileChange::Action::Added:
		case FileChange::Action::Modified: {
			std::error_code ec;
			if (!std::filesystem::exists(path, ec))
				break;
			const bool wasKnown = m_registry.findByPath(m_registry.makeRelative(path)) != nullptr;
			const AssetMetadata* metadata = m_registry.onFileAdded(path);
			if (metadata && (change.action == FileChange::Action::Modified || isMeta || wasKnown))
				reload.push_back(metadata->id);
			break;
		}
		}
	}
	if (rescan)
		m_registry.scan(m_registry.getRoot());
	std::sort(reload.begin(), reload.end(), [](UUID a, UUID b) { return a.getValue() < b.getValue(); });
	reload.erase(std::unique(reload.begin(), reload.end()), reload.end());
	for (UUID id : reload) {
		// Okunamamış prefab: dosyası değişti, bir sonraki istekte yeniden denenir.
		if (Slot* failed = m_slots.contains(id) ? m_slots.at(id).get() : nullptr; failed && failed->state == State::Failed && !failed->prefab)
			failed->state = State::NotLoaded;
		const Slot* slot = findSlot(id);
		const AssetMetadata* metadata = m_registry.get(id);
		if (!slot || slot->state != State::Loaded || !metadata)
			continue;	// hiç yüklenmemiş: istendiğinde güncel haliyle yüklenecek
		CATALYST_CORE_INFO("Asset değişti, yeniden yükleniyor: {0}", metadata->path);
		switch (metadata->type) {
		case AssetType::Texture:
		case AssetType::Model:
		case AssetType::AudioClip:
		case AssetType::Font:
			startFileLoad(id, *metadata);
			break;
		case AssetType::Material:
			loadMaterialFile(id);
			break;
		case AssetType::Prefab:
			loadPrefabFile(id);
			break;
		default:
			break;	// shader'ları RHI cihazı yeniden derler (Application dosya olaylarını ona da iletir)
		}
	}
	++m_generation;
}

// --- Modeli sahneye ekleme ---

Entity Catalyst::instantiateModel(AssetManager& assets, Scene& scene, UUID modelID, Entity parent) {
	const ModelAsset* model = assets.getModel(modelID);
	if (!model) {
		assets.waitForLoads();
		model = assets.getModel(modelID);
	}
	if (!model)
		return {};
	const Entity root = scene.createEntity(model->name, parent);
	// Node'lar önce-ebeveyn sırasıyla: her nesnenin parent'ı kendisinden önce oluşur.
	std::vector<Entity> entities(model->nodes.size());
	for (size_t i = 0; i < model->nodes.size(); ++i) {
		const ModelNode& node = model->nodes[i];
		const Entity nodeParent = node.parent >= 0 && static_cast<size_t>(node.parent) < i ? entities[static_cast<size_t>(node.parent)] : root;
		const Entity entity = scene.createEntity(node.name, nodeParent);
		Transform& transform = entity.getTransform();
		transform.position = Vector3(node.translation.x, node.translation.y, node.translation.z);
		transform.rotation = Quaternion(node.rotation.x, node.rotation.y, node.rotation.z, node.rotation.w).normalized();
		transform.scale = Vector3(node.scale.x, node.scale.y, node.scale.z);
		entities[i] = entity;
	}
	// Mesh'ler (kemikler artık var): her alt mesh'in materyali (glTF primitive'inin materyali) aynı sıradaki yuvaya.
	for (size_t i = 0; i < model->nodes.size(); ++i) {
		const ModelNode& node = model->nodes[i];
		if (node.mesh < 0 || static_cast<size_t>(node.mesh) >= model->meshes.size())
			continue;
		const auto meshIndex = static_cast<size_t>(node.mesh);
		std::vector<Material> materials;
		if (meshIndex < model->meshMaterials.size()) {
			for (const uint32_t slot : model->meshMaterials[meshIndex]) {
				const uint32_t index = slot < model->materials.size() ? slot : 0;
				materials.push_back(model->materials.empty() ? Material() : Material(model->materials[index]));
			}
		}
		const UUID meshID = model->meshes[meshIndex];
		const bool skinned = node.skin >= 0 && static_cast<size_t>(node.skin) < model->skins.size() && !model->skins[static_cast<size_t>(node.skin)].joints.empty()
			&& assets.getMeshSkin(meshID) != nullptr;
		if (skinned) {
			SkinnedMeshRenderer& renderer = entities[i].addComponent<SkinnedMeshRenderer>();
			renderer.mesh = Mesh(meshID);
			renderer.materials = std::move(materials);
			for (const uint32_t joint : model->skins[static_cast<size_t>(node.skin)].joints)
				renderer.bones.push_back(joint < entities.size() ? entities[joint] : Entity());
		}
		else {
			MeshRenderer& renderer = entities[i].addComponent<MeshRenderer>();
			renderer.mesh = Mesh(meshID);
			renderer.materials = std::move(materials);
		}
	}
	if (!model->animations.empty()) {
		Animator& animator = root.addComponent<Animator>();
		for (const UUID clip : model->animations)
			animator.clips.push_back(AnimationClip(clip));
	}
	return root;
}
