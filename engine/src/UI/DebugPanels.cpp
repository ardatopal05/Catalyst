#include "UI/DebugPanels.h"
#include "Core/Application.h"
#include "Core/Log/Log.h"
#include "Core/Time.h"
#include "Renderer/SceneRenderer.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

using namespace Catalyst;
using namespace Catalyst::UI;

namespace {
	const char* levelName(LogLevel level) {
		switch (level) {
		case LogLevel::Trace:    return "Trace";
		case LogLevel::Debug:    return "Debug";
		case LogLevel::Info:     return "Bilgi";
		case LogLevel::Warn:     return "Uyarı";
		case LogLevel::Error:    return "Hata";
		case LogLevel::Critical: return "Kritik";
		}
		return "";
	}

	ImVec4 levelColor(LogLevel level) {
		switch (level) {
		case LogLevel::Trace:    return { 0.55f, 0.55f, 0.55f, 1.0f };
		case LogLevel::Debug:    return { 0.70f, 0.75f, 0.80f, 1.0f };
		case LogLevel::Info:     return { 0.90f, 0.92f, 0.95f, 1.0f };
		case LogLevel::Warn:     return { 1.00f, 0.80f, 0.30f, 1.0f };
		case LogLevel::Error:    return { 1.00f, 0.40f, 0.35f, 1.0f };
		case LogLevel::Critical: return { 1.00f, 0.20f, 0.60f, 1.0f };
		}
		return { 1.0f, 1.0f, 1.0f, 1.0f };
	}

	std::string formatEntry(const LogEntry& entry) {
		return std::format("[{}] {}: {}", entry.time, entry.logger, entry.message);
	}
}

// --- İstatistikler ---

void StatsPanel::draw(RHI::Device& device, bool* open) {
	// Geçmiş, panel kapalıyken de dolar: açılınca boş grafik görünmesin.
	m_frameTimes[m_historyOffset] = Time::getDeltaTime().getMilliseconds();
	m_historyOffset = (m_historyOffset + 1) % HistorySize;

	if (!ImGui::Begin("İstatistikler", open)) {
		ImGui::End();
		return;
	}
	const FrameStats& frame = Time::getFrameStats();
	ImGui::Text("%.0f FPS   %.2f ms", frame.fps, frame.averageFrameTimeMs);
	ImGui::TextDisabled("min %.2f ms, maks %.2f ms (yarım saniyelik pencere)", frame.minFrameTimeMs, frame.maxFrameTimeMs);

	const float maxTime = *std::max_element(m_frameTimes.begin(), m_frameTimes.end());
	const std::string overlay = std::format("frame süresi (maks {:.1f} ms)", maxTime);
	ImGui::PlotLines("##frameTimes", m_frameTimes.data(), static_cast<int>(HistorySize), static_cast<int>(m_historyOffset),
		overlay.c_str(), 0.0f, std::max(maxTime * 1.2f, 1.0f), ImVec2(-FLT_MIN, 70.0f));

	const RHI::CommandListStats& stats = device.getLastFrameStats();
	if (ImGui::BeginTable("##drawStats", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
		const auto row = [](const char* label, uint32_t value) {
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(label);
			ImGui::TableNextColumn();
			ImGui::Text("%u", value);
		};
		row("Draw call", stats.drawCalls);
		row("Üçgen", stats.triangles);
		row("Pipeline değişimi", stats.pipelineChanges);
		row("Render pass", stats.renderPasses);
		row("Atlanan çizim", stats.skippedDraws);
		ImGui::EndTable();
	}

	ImGui::SeparatorText("Grafik cihazı");
	const RHI::DeviceInfo& info = device.getInfo();
	ImGui::Text("%s %s", info.apiName.c_str(), info.apiVersion.c_str());
	ImGui::TextWrapped("%s (%s)", info.deviceName.c_str(), info.vendor.c_str());
	// Grafik API'si çalışırken değiştirilebilir (frame sonunda; GPU kaynakları yeni API'de yeniden kurulur).
	for (GraphicsAPI api : { GraphicsAPI::OpenGL, GraphicsAPI::Vulkan }) {
		ImGui::BeginDisabled(!RHI::Device::isSupported(api));
		if (ImGui::RadioButton(toString(api), device.getAPI() == api) && device.getAPI() != api)
			Application::get().requestGraphicsAPI(api);
		ImGui::EndDisabled();
		ImGui::SameLine();
	}
	ImGui::NewLine();
	bool vsync = device.isVSync();
	if (ImGui::Checkbox("VSync", &vsync))
		device.setVSync(vsync);
	ImGui::SameLine();
	if (ImGui::Button("Cihazı yeniden oluştur"))
		Application::get().recreateGraphicsDevice();
	ImGui::SetItemTooltip("Bütün GPU kaynakları yeniden kurulur; handle'lar geçerli kalır (F5).");
	ImGui::End();
}

// --- Log konsolu ---

void LogConsolePanel::draw(bool* open) {
	LogBuffer& buffer = Log::getBuffer();
	const size_t previousCount = m_entries.size();
	buffer.copySince(m_lastSequence, m_entries);
	if (!m_entries.empty())
		m_lastSequence = m_entries.back().sequence;
	if (m_entries.size() > LogBuffer::Capacity)
		m_entries.erase(m_entries.begin(), m_entries.begin() + static_cast<std::ptrdiff_t>(m_entries.size() - LogBuffer::Capacity));
	const bool newEntries = m_entries.size() != previousCount || (!m_entries.empty() && previousCount == LogBuffer::Capacity);

	if (!ImGui::Begin("Log", open)) {
		ImGui::End();
		return;
	}

	for (size_t level = 0; level < m_showLevel.size(); ++level) {
		const auto logLevel = static_cast<LogLevel>(level);
		const uint64_t count = buffer.getCount(logLevel);
		const std::string label = count > 0 && logLevel >= LogLevel::Warn ? std::format("{} ({})", levelName(logLevel), count) : levelName(logLevel);
		ImGui::PushStyleColor(ImGuiCol_Text, levelColor(logLevel));
		ImGui::Checkbox(label.c_str(), &m_showLevel[level]);
		ImGui::PopStyleColor();
		ImGui::SameLine();
	}
	if (ImGui::Button("Temizle")) {
		buffer.clear();
		m_entries.clear();
	}
	ImGui::SameLine();
	const bool copy = ImGui::Button("Kopyala");
	ImGui::SameLine();
	ImGui::Checkbox("Otomatik kaydır", &m_autoScroll);
	ImGui::SetNextItemWidth(-FLT_MIN);
	m_filter.DrawWithHint("##filter", "filtre (ör. hata,-shader)");
	ImGui::Separator();

	std::vector<const LogEntry*> visible;
	visible.reserve(m_entries.size());
	std::string line;
	for (const LogEntry& entry : m_entries) {
		if (!m_showLevel[static_cast<size_t>(entry.level)])
			continue;
		if (m_filter.IsActive()) {
			line = formatEntry(entry);
			if (!m_filter.PassFilter(line.c_str()))
				continue;
		}
		visible.push_back(&entry);
	}
	if (copy) {
		std::string text;
		for (const LogEntry* entry : visible)
			text += formatEntry(*entry) + "\n";
		ImGui::SetClipboardText(text.c_str());
	}

	if (ImGui::BeginChild("##logLines", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar)) {
		const bool atBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(visible.size()));
		while (clipper.Step()) {
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
				const LogEntry& entry = *visible[static_cast<size_t>(i)];
				line = formatEntry(entry);
				ImGui::PushStyleColor(ImGuiCol_Text, levelColor(entry.level));
				ImGui::TextUnformatted(line.c_str());
				ImGui::PopStyleColor();
			}
		}
		clipper.End();
		if (m_autoScroll && newEntries && atBottom)
			ImGui::SetScrollHereY(1.0f);
	}
	ImGui::EndChild();
	ImGui::End();
}

// --- Shader'lar ---

void UI::drawShaderPanel(RHI::Device& device, bool* open) {
	if (!ImGui::Begin("Shader'lar", open)) {
		ImGui::End();
		return;
	}
	const std::vector<RHI::ShaderStatus> statuses = device.getShaderStatuses();
	const auto failed = std::count_if(statuses.begin(), statuses.end(), [](const auto& s) { return !s.lastError.empty(); });
	if (ImGui::Button("Tümünü yeniden yükle")) {
		for (const RHI::ShaderStatus& status : statuses)
			device.reloadShader(status.handle);
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%zu shader, %td hatalı. Dosya kaydedilince kendiliğinden yeniden derlenir.", statuses.size(), failed);

	if (ImGui::BeginTable("##shaders", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
		ImGui::TableSetupColumn("Ad", ImGuiTableColumnFlags_WidthStretch, 2.0f);
		ImGui::TableSetupColumn("Durum", ImGuiTableColumnFlags_WidthStretch, 1.5f);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableHeadersRow();
		for (size_t i = 0; i < statuses.size(); ++i) {
			const RHI::ShaderStatus& status = statuses[i];
			ImGui::PushID(static_cast<int>(i));
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(status.name.c_str());
			ImGui::SetItemTooltip("%s", status.path.c_str());
			ImGui::TableNextColumn();
			if (status.compiled && status.lastError.empty())
				ImGui::TextColored({ 0.45f, 0.85f, 0.45f, 1.0f }, "Hazır");
			else if (status.compiled)
				ImGui::TextColored({ 1.0f, 0.8f, 0.3f, 1.0f }, "Hata (önceki sürüm çalışıyor)");
			else
				ImGui::TextColored({ 1.0f, 0.4f, 0.35f, 1.0f }, "Derlenemedi");
			if (!status.lastError.empty())
				ImGui::SetItemTooltip("%s", status.lastError.c_str());
			ImGui::TableNextColumn();
			if (ImGui::SmallButton("Yeniden yükle"))
				device.reloadShader(status.handle);
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	for (const RHI::ShaderStatus& status : statuses) {
		if (status.lastError.empty())
			continue;
		if (ImGui::CollapsingHeader(std::format("{} hatası##{}", status.name, status.path).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
			ImGui::TextWrapped("%s", status.lastError.c_str());
	}
	ImGui::End();
}

// --- Render ayarları ---

void UI::drawRenderSettingsPanel(SceneRenderSettings& settings, SceneEnvironment& environment, bool* open) {
	if (!ImGui::Begin("Render Ayarları", open)) {
		ImGui::End();
		return;
	}
	ImGui::SeparatorText("Görüntü");
	ImGui::ColorEdit3("Arka plan", &environment.clearColor.x);
	ImGui::Checkbox("Wireframe", &settings.wireframe);
	ImGui::SameLine();
	ImGui::Checkbox("Debug çizimleri", &settings.debugDraw);
	ImGui::SliderFloat("Pozlama", &settings.exposure, 0.1f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic);

	ImGui::SeparatorText("Directional ışık");
	// Yön, iki açıyla düzenlenir: yükseklik (ışık ne kadar yukarıdan) ve yatay açı.
	glm::vec3 direction = glm::length(environment.light.direction) > 0.0f ? glm::normalize(environment.light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
	float elevation = glm::degrees(std::asin(std::clamp(-direction.y, -1.0f, 1.0f)));
	float azimuth = glm::degrees(std::atan2(-direction.x, -direction.z));
	bool changed = ImGui::SliderFloat("Yükseklik", &elevation, -89.0f, 89.0f, "%.0f°");
	changed |= ImGui::SliderFloat("Yatay açı", &azimuth, -180.0f, 180.0f, "%.0f°");
	if (changed) {
		const float el = glm::radians(elevation), az = glm::radians(azimuth);
		environment.light.direction = { -std::cos(el) * std::sin(az), -std::sin(el), -std::cos(el) * std::cos(az) };
	}
	ImGui::ColorEdit3("Işık rengi", &environment.light.color.x);
	ImGui::SliderFloat("Yoğunluk", &environment.light.intensity, 0.0f, 10.0f, "%.2f");

	ImGui::SeparatorText("Ortam");
	ImGui::ColorEdit3("Ortam rengi", &environment.ambientColor.x);
	ImGui::SliderFloat("Ortam yoğunluğu", &environment.ambientIntensity, 0.0f, 2.0f, "%.2f");
	ImGui::End();
}
