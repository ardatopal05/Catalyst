#pragma once
#include <Catalyst.h>

#include <chrono>
#include <cstdint>
#include <vector>

// API değiştirme stres testi (roadmap 4): belirli aralıklarla OpenGL <-> Vulkan; sonda geçiş süreleri, hata/uyarı
// sayısı ve her turdaki süreç belleği (sızıntı turdan tura büyür) log'lanır.
//   sandbox --api-switch-test=N   N geçiş yapar ve uygulamayı kapatır; çalışırken Shift+F6 (20 geçiş)
class ApiSwitchTest {
public:
	static constexpr uint32_t IntervalFrames = 20;	// her geçişten sonra bu kadar frame çizilir

	// --api-switch-test=N verilmişse testi başlatır (bitince uygulama kapanır).
	void startFromCommandLine(const Catalyst::ApplicationCommandLineArgs& args);
	void start(uint32_t switches, bool exitWhenDone);
	// Her frame (sahne çizilmeden önce).
	void update(Catalyst::Application& app);
	// GraphicsDeviceRecreatedEvent geldiğinde.
	void onDeviceRecreated();
	bool isActive() const { return m_active; }

	static Catalyst::GraphicsAPI otherAPI(Catalyst::GraphicsAPI api) {
		return api == Catalyst::GraphicsAPI::OpenGL ? Catalyst::GraphicsAPI::Vulkan : Catalyst::GraphicsAPI::OpenGL;
	}
private:
	void finish(Catalyst::Application& app);

	bool m_active = false;
	bool m_exitWhenDone = false;
	bool m_waitingForSwitch = false;
	uint32_t m_total = 0, m_remaining = 0, m_done = 0, m_frames = 0;
	uint64_t m_errorsAtStart = 0, m_warningsAtStart = 0;
	double m_totalMs = 0.0, m_maxMs = 0.0;
	std::chrono::steady_clock::time_point m_switchStart{};
	std::vector<double> m_openGLMemoryMB, m_vulkanMemoryMB;
};
