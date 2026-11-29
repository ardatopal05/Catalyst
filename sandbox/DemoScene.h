#pragma once
#include <Catalyst.h>

#include <array>
#include <string>
#include <vector>

// Sandbox'ın demo sahnesi ve onun kaynakları. Faz 6'ya (asset sistemi) kadar mesh, texture, materyal ve modeller
// burada oluşturulup tutulur; sahnedeki MeshRenderer'lar bunları gösterir. Sahne, sahnedeki her şeyden önce
// silinmemeli: sahneler (düzenlenen + Play kopyası) bu nesneden önce yok edilir.
class DemoAssets {
public:
	struct ModelEntry {
		const char* name;
		const char* path;
	};

	void create(Catalyst::RHI::Device& device, const Catalyst::SceneRenderer& renderer);
	void destroy(Catalyst::RHI::Device& device);
	// Grafik cihazı yeniden oluşturulunca: modelin büyük verisi (OwnerReuploads) dosyadan yeniden yüklenir.
	void onDeviceRecreated(Catalyst::RHI::Device& device);

	// Bulunan glTF modelleri (depodaki Lantern; varsa DamagedHelmet).
	const std::vector<ModelEntry>& getModels() const { return m_models; }
	size_t getModelIndex() const { return m_modelIndex; }
	bool loadModel(Catalyst::RHI::Device& device, size_t index);
	const Catalyst::Model& getModel() const { return m_model; }

	Catalyst::Mesh plane, cube, sphere, capsule;
	Catalyst::Material ground, red, blue, green, gold, missing;
private:
	static constexpr std::array<ModelEntry, 2> AvailableModels = { {
		{ "Lantern (CC0)", "project://assets/models/Lantern/Lantern.glb" },
		{ "DamagedHelmet", "project://assets/models/DamagedHelmet/DamagedHelmet.glb" },
	} };

	Catalyst::MaterialDefaults m_defaults;
	Catalyst::RHI::TextureHandle m_groundTexture;
	std::vector<ModelEntry> m_models;
	size_t m_modelIndex = 0;
	Catalyst::Model m_model;
};

// Demo sahnesini kurar: kamera, güneş ve iki nokta/spot ışık, zemin, model, primitive'ler ve dönen bir platform
// (parent'ı dönen çocuklar). Sahnede hiçbir çizim kodu yok: motor sahnedeki MeshRenderer'ları kendisi çizer.
void buildDemoScene(Catalyst::Scene& scene, const DemoAssets& assets);
// Modeli sahneye ekler: "Model" (dönen, ~2 birime ölçeklenmiş kök) -> tabanı orijine oturtan pivot -> mesh'ler.
Catalyst::Entity addModelToScene(Catalyst::Scene& scene, const DemoAssets& assets, bool normalizeSize = true);
// Draw call başına maliyeti ölçmek için: size x size küp (her biri ayrı entity).
void buildStressScene(Catalyst::Scene& scene, const DemoAssets& assets, uint32_t size);
