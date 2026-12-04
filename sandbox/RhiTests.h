#pragma once
#include <Catalyst.h>

#include <memory>
#include <string>
#include <vector>

// RHI testleri: compute (StructuredBuffer, RWStructuredBuffer, atomik sayaç, RWTexture2D/2DArray/3D), texture dizileri,
// küpler ve 3D texture'lar, alt kaynak görünümleri, mip/katman hedefleri, indirect çizim ve dispatch, bariyerler, salt
// okunur derinlik + karşılaştırmalı örnekleme, paketli ve yarım hassasiyetli formatlar, GPU zaman ölçümü ve #include
// eden shader'ın hot reload'u. Her grafik API'sinde (çalışırken geçilerek) GPU'da çalıştırılır; sonuçlar okunup
// beklenen değerlerle karşılaştırılır. Kaynaklar bir kez oluşturulur: API değişince cihazın onları yeniden kurması da
// test edilir.
//
//   sandbox --rhi-tests    çıkış kodu = başarısız kontrol sayısı
//
// Shader'lar: project://rhi-tests/ (depoda). Hot reload testinin dosyaları: project://Library/RhiTests/ (depoda değil).
class RhiTestLayer : public Catalyst::Layer {
public:
	RhiTestLayer();
	~RhiTestLayer() override;

	static bool isRequested(const Catalyst::ApplicationCommandLineArgs& args);
	static int getExitCode() { return s_exitCode; }

	void onAttach() override;
	void onDetach() override;
	void onUpdate(Catalyst::Timestep ts) override;
	void onEvent(Catalyst::Event& event) override;
private:
	struct Resources;
	enum class Phase { Run, Verify, VerifyReload, Timers, Switching, Done };

	void createResources();
	void recordTests(Catalyst::RHI::CommandList& commandList);
	void recordReload(Catalyst::RHI::CommandList& commandList);
	void verifyTests();
	void verifyReload(uint32_t expected);
	bool changeReloadValue(uint32_t value);
	void checkShaders();
	void scanTimings();
	void checkTimings();
	void finishApi();

	// Kontrol sonucu: başarısızsa log'a yazar ve sayar.
	bool expect(bool condition, const std::string& label);

	std::unique_ptr<Resources> m_resources;
	std::vector<Catalyst::GraphicsAPI> m_apis;
	size_t m_apiIndex = 0;
	Phase m_phase = Phase::Run;
	uint32_t m_phaseFrames = 0;
	uint32_t m_checks = 0, m_failures = 0, m_apiFailures = 0;
	std::vector<std::string> m_foundTimers;

	static inline int s_exitCode = 0;
};
