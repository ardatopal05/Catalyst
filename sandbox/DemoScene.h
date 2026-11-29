#pragma once
#include <Catalyst.h>

#include <cstdint>
#include <vector>

// Sandbox'ın demo sahnesi. Mesh, materyal, texture ve modeller asset'tir (sandbox/assets): sahne yalnızca onlara
// kimlikle bağlıdır; GPU nesnelerini asset yöneticisi tutar. Sahne kaydedilince scenes/Demo.cscene'e yazılır.
namespace Demo {
	struct ModelEntry {
		const char* name;
		const char* path;	// asset klasörüne göre
	};

	inline constexpr ModelEntry Models[] = {
		{ "Lantern (CC0)", "models/Lantern/Lantern.glb" },
		{ "DamagedHelmet", "models/DamagedHelmet/DamagedHelmet.glb" },	// lisansı yüzünden depoda değil
	};
	inline constexpr const char* ScenePath = "project://assets/scenes/Demo.cscene";

	// Asset klasöründe bulunan modeller.
	std::vector<ModelEntry> getAvailableModels(Catalyst::AssetManager& assets);

	// Kamera, güneş, nokta ve spot ışık, zemin, model, primitive'ler ve dönen bir platform (parent'ı dönen çocuklar).
	void buildScene(Catalyst::Scene& scene, Catalyst::AssetManager& assets, const char* modelPath);
	// "Model" (dönen, ~2 birime ölçeklenmiş kök) -> tabanı orijine oturtan pivot -> modelin mesh'leri.
	Catalyst::Entity addModel(Catalyst::Scene& scene, Catalyst::AssetManager& assets, const char* modelPath);
	// Draw call başına maliyeti ölçmek için: size x size küp (her biri ayrı entity).
	void buildStressScene(Catalyst::Scene& scene, uint32_t size);
}
