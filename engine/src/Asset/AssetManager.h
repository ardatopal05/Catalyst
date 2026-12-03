#pragma once
#include "Core/Base.h"
#include "Asset/AssetTypes.h"
#include "Catalyst/Scene/Entity.h"
#include "Platform/FileWatcher.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/GpuMesh.h"
#include "Renderer/ModelLoader.h"
#include "RHI/RHITypes.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Catalyst {
	struct AnimationClipData;
	struct AudioClipData;
	struct FontData;
	struct PrefabData;
	class Scene;
	struct Image;

	struct TextureAsset {
		RHI::TextureHandle texture;
		uint32_t width = 0;
		uint32_t height = 0;
	};

	// Yazı tipinin oyun arayüzü hali: harf ölçüleri ve atlas texture'ı (RGBA8, linear veri).
	struct FontAsset {
		std::shared_ptr<const FontData> data;
		RHI::TextureHandle texture;
	};

	// Bir glTF modelinin sahneye eklenebilir hali: alt asset'lerin (mesh, materyal, animasyon) kimlikleri + node ağacı.
	struct ModelAsset {
		std::string name;
		std::vector<UUID> meshes;		// glTF mesh sırasıyla
		std::vector<UUID> materials;	// glTF materyal sırasıyla
		std::vector<UUID> animations;	// glTF animasyon sırasıyla (AnimationClip)
		std::vector<std::vector<uint32_t>> meshMaterials;	// mesh başına, alt mesh'lerin materials'taki yuvaları
		std::vector<ModelInstance> instances;
		std::vector<ModelNode> nodes;
		std::vector<ModelSkin> skins;
		AABB bounds;
	};

	// Asset'lerin motor tarafı (roadmap 6.3): kimlikten GPU nesnesine. İki implementasyon aynı arayüzü paylaşır:
	//   EditorAssetManager  : proje klasöründeki kaynak dosyalardan, .meta ve import ayarlarıyla; değişiklikleri izler
	//   RuntimeAssetManager : (Faz 12) paketlenmiş asset'lerden okur, importer içermez
	//
	// Kullanıcı bunu görmez: script'ler Mesh / Material / Texture referanslarıyla çalışır (Catalyst/Asset.h).
	// get* fonksiyonları asset yüklenmemişse yüklemeyi başlatır ve hazır olana kadar nullptr döner (çağıran bir sonraki
	// frame tekrar sorar; renderer o arada çizmez ya da yedek texture kullanır).
	class CATALYST_API AssetManager {
	public:
		virtual ~AssetManager() = default;

		// Kullanıcı API'sinin (Mesh::primitive, Material::load...) kullandığı yönetici. Application kurar.
		static AssetManager* getCurrent() { return s_current; }
		static void setCurrent(AssetManager* manager) { s_current = manager; }

		virtual const AssetMetadata* getMetadata(UUID id) const = 0;
		// Asset klasörüne göre yol ("materials/Kirmizi.cmat").
		virtual UUID findByPath(std::string_view path) const = 0;
		virtual std::vector<const AssetMetadata*> getAssets() const = 0;

		virtual const TextureAsset* getTexture(UUID id) = 0;
		virtual const GpuMesh* getMesh(UUID id) = 0;
		// Mesh'in fizik kopyası (MeshCollider). Yüklenmemişse yüklemeyi başlatır ve nullptr döner.
		virtual std::shared_ptr<const CollisionMesh> getCollisionMesh(UUID id) = 0;
		// Skin'li mesh'in eklem verisi (GPU olmadan da). Skin'siz mesh ya da yükleniyorsa nullptr.
		virtual std::shared_ptr<const MeshSkin> getMeshSkin(UUID id) = 0;
		// Animasyon klibinin verisi (modelin alt asset'i). Yüklenmemişse modelin yüklemesini başlatır ve nullptr döner.
		virtual std::shared_ptr<const AnimationClipData> getAnimationClip(UUID id) = 0;
		// Prefab'ın içeriği. Hemen yüklenir (küçük metin dosyası); okunamazsa nullptr. Dosya değişince yeni veri döner
		// (eski veriyi tutan örnekler farkı ona göre bulur).
		virtual std::shared_ptr<const PrefabData> getPrefab(UUID id) = 0;
		// Ses dosyasının verisi (çözülmüş ya da sıkıştırılmış). Yüklenmemişse yüklemeyi başlatır (işçi thread'de) ve nullptr
		// döner. Dosya değişince yeni veri döner; eskisini çalan sesler onu tutar.
		virtual std::shared_ptr<const AudioClipData> getAudioClip(UUID id) = 0;
		// Yazı tipinin atlası ve ölçüleri. Yüklenmemişse yüklemeyi başlatır (atlas işçi thread'de üretilir ya da önbellekten
		// okunur) ve nullptr döner. Dosya değişince yeni atlas.
		virtual const FontAsset* getFont(UUID id) = 0;
		virtual const GpuMaterial* getMaterial(UUID id) = 0;
		virtual const ModelAsset* getModel(UUID id) = 0;
		virtual RHI::ShaderHandle getShader(UUID id) = 0;
		virtual bool isLoading(UUID id) const = 0;

		// Materyal düzenleme (Material referansı, Inspector). Tanımı değiştirmek GPU'yu hemen günceller.
		virtual const MaterialDefinition* getMaterialDefinition(UUID id) = 0;
		virtual const MaterialLayout* getMaterialLayout(UUID id) = 0;
		virtual void setMaterialDefinition(UUID id, const MaterialDefinition& definition) = 0;
		// Dosyası olan materyali .cmat'a yazar.
		virtual bool saveMaterial(UUID id) = 0;

		// Kodda oluşturulan (dosyası olmayan, kaydedilmeyen) asset'ler.
		virtual UUID createTexture(const Image& image, bool sRGB, std::string_view name) = 0;
		virtual UUID createMesh(const MeshData& data, std::string_view name) = 0;
		virtual UUID createMaterial(const MaterialDefinition& definition, std::string_view name) = 0;
		// Dosyasız prefab (testler, kodda oluşturulan içerik); metin .cprefab biçiminde.
		virtual UUID createPrefab(std::string_view text, std::string_view name) = 0;
		// Dosyasız ses (testler, kodda üretilen ses).
		virtual UUID createAudioClip(std::shared_ptr<const AudioClipData> data, std::string_view name) = 0;

		// Ana thread, her frame: biten yüklemeleri GPU'ya çıkarır, bağımlıları (materyaller) günceller.
		virtual void update() = 0;
		// Başlamış bütün yüklemeler bitene kadar bekler (render testleri, sahne açılışı).
		virtual void waitForLoads() = 0;
		virtual void onDeviceRecreated() = 0;
		virtual void onShadersReloaded(std::span<const RHI::ShaderHandle> shaders) = 0;
		virtual void onFilesChanged(std::span<const FileChange> changes) = 0;

		virtual const MaterialDefaults& getMaterialDefaults() const = 0;

		// Bir asset yüklenince ya da değişince artar (render önbellekleri bununla geçersizlenir).
		uint64_t getGeneration() const { return m_generation; }
	protected:
		uint64_t m_generation = 1;
	private:
		static inline AssetManager* s_current = nullptr;
	};

	// Modeli sahneye ekler (model yüklenmemişse yüklenmesini bekler): model adında bir kök (parent verilirse onun çocuğu) ve
	// altında glTF'in node ağacı (her node bir nesne, yerel dönüşümüyle). Mesh'li node'larda MeshRenderer, skin'li olanlarda
	// kemikleri bağlanmış SkinnedMeshRenderer; animasyonu olan modelin kökünde bütün klipleriyle bir Animator. Model
	// bulunamazsa geçersiz entity.
	CATALYST_API Entity instantiateModel(AssetManager& assets, Scene& scene, UUID model, Entity parent = {});
}
