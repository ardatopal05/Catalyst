#include "ApiSwitchTest.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

using namespace Catalyst;

void ApiSwitchTest::startFromCommandLine(const ApplicationCommandLineArgs& args) {
	constexpr std::string_view prefix = "--api-switch-test=";
	for (int i = 1; i < args.count; ++i) {
		const std::string_view argument = args[i] ? args[i] : "";
		if (argument.starts_with(prefix))
			start(static_cast<uint32_t>(std::max(1, std::atoi(argument.substr(prefix.size()).data()))), true);
	}
}

void ApiSwitchTest::start(uint32_t switches, bool exitWhenDone) {
	if (!RHI::Device::isSupported(GraphicsAPI::Vulkan)) {
		CATALYST_ERROR("API değiştirme testi: Vulkan desteklenmiyor.");
		return;
	}
	*this = {};
	m_active = true;
	m_remaining = switches;
	m_total = switches;
	m_exitWhenDone = exitWhenDone;
	m_errorsAtStart = Log::getBuffer().getCount(LogLevel::Error) + Log::getBuffer().getCount(LogLevel::Critical);
	m_warningsAtStart = Log::getBuffer().getCount(LogLevel::Warn);
	CATALYST_INFO("API değiştirme testi başladı: {0} geçiş, her {1} frame'de bir", switches, IntervalFrames);
}

void ApiSwitchTest::update(Application& app) {
	if (!m_active || m_waitingForSwitch)
		return;
	if (++m_frames < IntervalFrames)
		return;
	m_frames = 0;
	// Bellek her API'de aynı noktada (geçişten IntervalFrames frame sonra) ölçülür.
	const double privateMB = static_cast<double>(getProcessMemoryUsage().privateBytes) / (1024.0 * 1024.0);
	(app.getGraphicsAPI() == GraphicsAPI::Vulkan ? m_vulkanMemoryMB : m_openGLMemoryMB).push_back(privateMB);
	if (m_remaining == 0) {
		finish(app);
		return;
	}
	--m_remaining;
	m_waitingForSwitch = true;
	m_switchStart = std::chrono::steady_clock::now();
	app.requestGraphicsAPI(otherAPI(app.getGraphicsAPI()));
}

void ApiSwitchTest::onDeviceRecreated() {
	if (!m_active)
		return;
	// Geçiş süresine modelin yeniden yüklenmesi de dahil (kullanıcının gördüğü bekleme).
	const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_switchStart).count();
	m_totalMs += milliseconds;
	m_maxMs = std::max(m_maxMs, milliseconds);
	++m_done;
	m_waitingForSwitch = false;
}

void ApiSwitchTest::finish(Application& app) {
	const uint64_t errors = Log::getBuffer().getCount(LogLevel::Error) + Log::getBuffer().getCount(LogLevel::Critical) - m_errorsAtStart;
	const uint64_t warnings = Log::getBuffer().getCount(LogLevel::Warn) - m_warningsAtStart;
	const double average = m_done > 0 ? m_totalMs / m_done : 0.0;
	CATALYST_INFO("API değiştirme testi bitti: {0}/{1} geçiş, ortalama {2:.0f} ms, en uzun {3:.0f} ms, {4} hata, {5} uyarı -> {6}",
		m_done, m_total, average, m_maxMs, errors, warnings, errors == 0 && warnings == 0 && m_done == m_total ? "GEÇTİ" : "BAŞARISIZ");
	const auto memoryList = [](const std::vector<double>& values) {
		std::string text;
		for (double value : values)
			text += std::format("{}{:.0f}", text.empty() ? "" : " ", value);
		return text;
	};
	CATALYST_INFO("Süreç belleği (private MB) - OpenGL turları: {0} | Vulkan turları: {1}", memoryList(m_openGLMemoryMB), memoryList(m_vulkanMemoryMB));
	const bool exit = m_exitWhenDone;
	*this = {};
	if (exit)
		app.close();
}
