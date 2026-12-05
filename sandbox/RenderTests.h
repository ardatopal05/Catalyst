#pragma once
#include <Catalyst.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

// Render testleri (roadmap 4): sabit kameralı test sahneleri (entity'lerden oluşan Scene'ler, roadmap 5) her grafik
// API'sinde SceneRenderer ile offscreen çizilir, GPU'dan okunur
// (copyTextureToBuffer + Readback buffer) ve referans görüntülerle toleranslı karşılaştırılır. API'ler aynı süreçte
// çalışırken değiştirilir (ör. OpenGL -> Vulkan); böylece geçişin kendisi de test edilir. Sonda API'lerin çıktıları
// birbiriyle de karşılaştırılır.
//
//   sandbox --render-tests                       karşılaştırır; çıkış kodu = başarısız karşılaştırma sayısı
//   sandbox --render-tests --update-references   referansları ilk API'nin çıktısıyla yeniden yazar
//
// Referanslar: project://render-tests/<sahne>.png (depoda; asset klasörünün dışında, asset sayılmasınlar). Çıktılar ve fark görüntüleri:
// project://Library/RenderTests/<api>/ (depoda değil).
class RenderTestLayer : public Catalyst::Layer {
public:
	explicit RenderTestLayer(bool updateReferences);

	static bool isRequested(const Catalyst::ApplicationCommandLineArgs& args, bool& updateReferences);
	static int getExitCode() { return s_exitCode; }

	void onAttach() override;
	void onDetach() override;
	void onUpdate(Catalyst::Timestep ts) override;
	void onEvent(Catalyst::Event& event) override;
private:
	struct TestCase;
	enum class Phase { Render, Read, Switching, Done };

	static constexpr size_t SceneCount = 25;
	static constexpr uint32_t PbrColumns = 6;
	static const std::array<TestCase, SceneCount>& testCases();
	void buildScenes();
	void renderScene(size_t index, Catalyst::RHI::CommandList& commandList);
	void readResults();
	void compareAcrossAPIs();
	void compareSameAs();
	bool report(const std::string& label, const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected,
		const std::filesystem::path& diffPath);
	Catalyst::Entity addShape(Catalyst::Scene& scene, const Catalyst::Mesh& mesh, const Catalyst::Material& material, const Catalyst::Vector3& position);
	void addPbrGrid(Catalyst::Scene& scene, uint32_t firstRow);
	void addShadowShowcase(Catalyst::Scene& scene);
	void checkUniform(const std::string& label, const std::vector<uint8_t>& pixels);

	bool m_updateReferences = false;
	std::vector<Catalyst::GraphicsAPI> m_apis;
	size_t m_apiIndex = 0;
	size_t m_sceneIndex = 0;
	Phase m_phase = Phase::Render;
	uint32_t m_comparisons = 0, m_failures = 0;
	// [api][sahne] -> RGBA8 pikseller
	std::vector<std::vector<std::vector<uint8_t>>> m_results;

	std::unique_ptr<Catalyst::SceneRenderer> m_renderer;
	std::array<std::unique_ptr<Catalyst::Scene>, SceneCount> m_scenes;
	Catalyst::RenderTarget m_displayTarget;
	std::vector<Catalyst::RHI::BufferHandle> m_readbacks;
	// Kodda oluşturulan asset'ler (asset yöneticisinde, kaydedilmez) ve projedeki Lantern modeli.
	Catalyst::Mesh m_plane, m_bigPlane, m_quad, m_cube, m_sphere, m_capsule;
	Catalyst::Material m_ground, m_fineGround, m_red, m_blue, m_green, m_missing, m_fence, m_glass;
	Catalyst::Material m_pbrGrid[4][PbrColumns];
	Catalyst::UUID m_lantern = Catalyst::UUID::invalid();
	Catalyst::UUID m_worm = Catalyst::UUID::invalid();
	Catalyst::Texture m_checker;
	Catalyst::Texture m_panorama;

	static inline int s_exitCode = 0;
};
