#pragma once
#include "Core/Base.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"

#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Catalyst {
	namespace RHI { class Device; }
	class JobSystem;

	// Editörün (ve Faz 7'ye kadar sandbox'ın) asset yöneticisi: proje klasöründeki kaynak dosyalardan çalışır.
	//
	//   - Açılışta asset klasörü taranır, eksik .meta'lar yazılır (AssetRegistry).
	//   - Asset'ler ilk istendiğinde yüklenir: dosya okuma, görüntü çözme ve glTF import'u işçi thread'lerde
	//     (JobSystem); GPU'ya yükleme ana thread'de, update() içinde. Hazır olana kadar texture yuvalarında gri yedek.
	//   - glTF import sonuçları project://Library/Imported altında önbelleklenir (ModelImporter).
	//   - Dosya değişince (onFilesChanged) asset yeniden yüklenir; ona bağlı materyaller güncellenir. Kimlikler ve
	//     sahnelerdeki referanslar değişmez.
	//   - Motorun hazır asset'leri (beyaz texture, küp, varsayılan materyal...) sabit kimliklerle baştan yüklüdür.
	class CATALYST_API EditorAssetManager final : public AssetManager {
	public:
		// device nullptr ise yalnızca kayıt defteri çalışır (testler). jobs nullptr ise yüklemeler ana thread'de.
		EditorAssetManager(RHI::Device* device, JobSystem* jobs);
		~EditorAssetManager() override;
		EditorAssetManager(const EditorAssetManager&) = delete;
		EditorAssetManager& operator=(const EditorAssetManager&) = delete;

		// assetRoot: projenin asset klasörü (taranır, izlenir). libraryDirectory: import önbelleği.
		void openProject(const std::filesystem::path& assetRoot, const std::filesystem::path& libraryDirectory);
		AssetRegistry& getRegistry() { return m_registry; }
		const AssetRegistry& getRegistry() const { return m_registry; }

		const AssetMetadata* getMetadata(UUID id) const override;
		UUID findByPath(std::string_view path) const override;
		std::vector<const AssetMetadata*> getAssets() const override;

		const TextureAsset* getTexture(UUID id) override;
		const GpuMesh* getMesh(UUID id) override;
		std::shared_ptr<const CollisionMesh> getCollisionMesh(UUID id) override;
		std::shared_ptr<const MeshSkin> getMeshSkin(UUID id) override;
		std::shared_ptr<const AnimationClipData> getAnimationClip(UUID id) override;
		std::shared_ptr<const PrefabData> getPrefab(UUID id) override;
		std::shared_ptr<const AudioClipData> getAudioClip(UUID id) override;
		const FontAsset* getFont(UUID id) override;
		const GpuMaterial* getMaterial(UUID id) override;
		const ModelAsset* getModel(UUID id) override;
		RHI::ShaderHandle getShader(UUID id) override;
		bool isLoading(UUID id) const override;

		const MaterialDefinition* getMaterialDefinition(UUID id) override;
		const MaterialLayout* getMaterialLayout(UUID id) override;
		void setMaterialDefinition(UUID id, const MaterialDefinition& definition) override;
		bool saveMaterial(UUID id) override;

		UUID createTexture(const Image& image, bool sRGB, std::string_view name) override;
		UUID createMesh(const MeshData& data, std::string_view name) override;
		UUID createMaterial(const MaterialDefinition& definition, std::string_view name) override;
		UUID createPrefab(std::string_view text, std::string_view name) override;
		UUID createAudioClip(std::shared_ptr<const AudioClipData> data, std::string_view name) override;

		void update() override;
		void waitForLoads() override;
		void onDeviceRecreated() override;
		void onShadersReloaded(std::span<const RHI::ShaderHandle> shaders) override;
		void onFilesChanged(std::span<const FileChange> changes) override;

		const MaterialDefaults& getMaterialDefaults() const override { return m_materialDefaults; }
	private:
		enum class State : uint8_t { NotLoaded, Loading, Loaded, Failed };

		struct MaterialData {
			MaterialDefinition definition;
			MaterialLayout layout;
			GpuMaterial gpu;
		};

		struct Slot {
			State state = State::NotLoaded;
			uint64_t loadToken = 0;		// bir yükleme sürerken yenisi başlarsa eskisinin sonucu atılır
			TextureAsset texture;
			GpuMesh mesh;
			std::shared_ptr<const CollisionMesh> collision;	// mesh'in fizik kopyası (GPU olmadan da)
			std::shared_ptr<const MeshSkin> skin;			// skin'li mesh'in eklemleri (GPU olmadan da)
			std::shared_ptr<const AnimationClipData> animation;
			std::unique_ptr<MaterialData> material;
			RHI::ShaderHandle shader;
			std::unique_ptr<ModelAsset> model;
			std::shared_ptr<const PrefabData> prefab;
			std::shared_ptr<const AudioClipData> audio;
			FontAsset font;
		};

		// İşçi thread'den ana thread'e: çözülmüş veri, GPU'ya yüklenmeyi bekliyor.
		struct LoadResult {
			UUID id;
			uint64_t token = 0;
			AssetType type = AssetType::None;
			std::optional<Image> image;
			std::optional<ModelData> model;
			std::shared_ptr<const AudioClipData> audio;
			std::shared_ptr<const FontData> font;
			std::string error;
		};

		Slot& getSlot(UUID id);
		const Slot* findSlot(UUID id) const;
		void createBuiltins();
		void addBuiltin(UUID id, AssetType type, std::string name);
		// Yükleme isteği (yüklüyse ya da yükleniyorsa bir şey yapmaz).
		void requestLoad(UUID id);
		void startFileLoad(UUID id, const AssetMetadata& metadata);
		void finishTexture(LoadResult& result);
		void finishModel(LoadResult& result);
		void finishAudio(LoadResult& result);
		void finishFont(LoadResult& result);
		bool loadMaterialFile(UUID id);
		// Prefab dosyasını okur; onu içeren (yüklü) prefab'lar da yeniden yüklenir.
		std::shared_ptr<const PrefabData> loadPrefabFile(UUID id);
		void buildMaterial(UUID id);
		void rebuildMaterialsUsing(UUID texture);
		void destroySlotGpu(Slot& slot);
		void processResults();
		// Import önbelleği: Library/Imported/<kimlik><uzantı> (proje açık değilse boş: önbellek yok).
		std::filesystem::path getCachePath(UUID id, std::string_view extension = ".cmodel") const;
		RHI::TextureHandle resolveTexture(UUID id);
		void forgetMaterialDependencies(UUID material);

		RHI::Device* m_device = nullptr;
		JobSystem* m_jobs = nullptr;
		AssetRegistry m_registry;
		std::filesystem::path m_libraryDirectory;
		std::unordered_map<UUID, std::unique_ptr<Slot>> m_slots;
		std::unordered_map<UUID, std::unordered_set<UUID>> m_textureUsers;	// texture -> onu kullanan materyaller
		std::unordered_map<UUID, std::unordered_set<UUID>> m_prefabUsers;	// prefab -> onun örneğini içeren prefab'lar
		std::unordered_set<UUID> m_prefabsLoading;
		MaterialDefaults m_materialDefaults;
		uint64_t m_nextToken = 1;

		std::mutex m_resultsMutex;
		std::vector<LoadResult> m_results;
		uint32_t m_pendingJobs = 0;	// yalnızca ana thread
	};
}
