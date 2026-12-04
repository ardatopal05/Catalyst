#include "UI/DebugPanels.h"
#include "Asset/AssetManager.h"
#include "Core/Application.h"
#include "Core/Log/Log.h"
#include "Core/Time.h"
#include "Catalyst/Scene/Scene.h"
#include "Renderer/GpuMesh.h"
#include "Renderer/SceneRenderer.h"
#include "RHI/RHIDevice.h"
#include "Scene/SceneHost.h"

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
	m_frameTimes[m_historyOffset] = Time::getUnscaledDeltaTime().getMilliseconds();
	m_historyOffset = (m_historyOffset + 1) % HistorySize;

	if (!ImGui::Begin("İstatistikler", open)) {
		ImGui::End();
		return;
	}
	const FrameStats& frame = getFrameStats();
	ImGui::Text("%.0f FPS   %.2f ms", frame.fps, frame.averageFrameTimeMs);
	ImGui::TextDisabled("min %.2f ms, maks %.2f ms (yarım saniyelik pencere)", frame.minFrameTimeMs, frame.maxFrameTimeMs);
	ImGui::Text("CPU %.2f ms | GPU bekleme %.2f ms | gönderme %.2f ms", frame.cpuMs, frame.waitMs, frame.submitMs);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("GPU bekleme büyükse darboğaz GPU (ya da vsync); CPU frame süresine yakınsa darboğaz CPU.");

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

void UI::drawRenderSettingsPanel(SceneRenderSettings& settings, Environment& environment, const SceneRenderStats* stats, bool* open) {
	if (!ImGui::Begin("Render Ayarları", open)) {
		ImGui::End();
		return;
	}
	ImGui::SeparatorText("Görüntü");
	ImGui::Checkbox("Wireframe", &settings.wireframe);
	ImGui::SameLine();
	ImGui::Checkbox("Debug çizimleri", &settings.debugDraw);
	ImGui::Checkbox("Frustum culling", &settings.frustumCulling);
	ImGui::SliderFloat("Pozlama", &settings.exposure, 0.1f, 8.0f, "%.2f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
	if (stats)
		ImGui::TextDisabled("Son görünüm: %u renderer, %u kırpıldı, %u çizim, %u ışık", stats->renderers, stats->culled, stats->drawCalls, stats->lights);

	ImGui::SeparatorText("Ortam ışığı");
	ImGui::ColorEdit3("Ortam rengi", &environment.ambientColor.r);
	ImGui::SliderFloat("Ortam yoğunluğu", &environment.ambientIntensity, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::End();
}

// --- Sahne hiyerarşisi ---

void SceneHierarchyPanel::draw(Scene& scene, bool* open) {
	if (!ImGui::Begin("Hiyerarşi", open)) {
		ImGui::End();
		return;
	}
	if (m_selection && m_selection.getScene() != &scene)
		m_selection = {};	// sahne değişti (Play / Stop)
	ImGui::TextDisabled("%s: %zu entity", scene.getName().c_str(), scene.getEntityCount());
	const float inspectorHeight = m_selection.isValid() ? ImGui::GetContentRegionAvail().y * 0.55f : 0.0f;
	if (ImGui::BeginChild("##tree", { 0.0f, -inspectorHeight }, ImGuiChildFlags_Borders)) {
		// Çok büyük sahnelerde (stres testi) her frame binlerce satır çizilmesin.
		constexpr size_t MaxRoots = 500;
		const std::vector<Entity> roots = scene.getRootEntities();
		for (size_t i = 0; i < std::min(roots.size(), MaxRoots); ++i)
			drawEntityNode(roots[i]);
		if (roots.size() > MaxRoots)
			ImGui::TextDisabled("... ve %zu kök entity daha", roots.size() - MaxRoots);
	}
	ImGui::EndChild();
	if (m_selection.isValid())
		drawInspector(m_selection);
	ImGui::End();
}

void SceneHierarchyPanel::drawEntityNode(Entity entity) {
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
	if (entity.getChildCount() == 0)
		flags |= ImGuiTreeNodeFlags_Leaf;
	if (entity == m_selection)
		flags |= ImGuiTreeNodeFlags_Selected;
	const bool inactive = !entity.isActiveInHierarchy();
	if (inactive)
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	const bool opened = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(entity.getID().getValue())), flags, "%s",
		entity.getName().c_str());
	if (inactive)
		ImGui::PopStyleColor();
	if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
		m_selection = entity;
	if (opened) {
		for (Entity child : entity.getChildren())
			drawEntityNode(child);
		ImGui::TreePop();
	}
}

void SceneHierarchyPanel::drawInspector(Entity entity) {
	ImGui::PushID(static_cast<int>(entity.getID().getValue()));
	bool active = entity.isActive();
	if (ImGui::Checkbox("##active", &active))
		entity.setActive(active);
	ImGui::SameLine();
	ImGui::TextUnformatted(entity.getName().c_str());
	if (!entity.getTag().empty()) {
		ImGui::SameLine();
		ImGui::TextDisabled("[%s]", entity.getTag().c_str());
	}

	Transform& transform = entity.getTransform();
	if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::DragFloat3("Konum", &transform.position.x, 0.05f);
		Vector3 euler = transform.getEulerAngles();
		if (ImGui::DragFloat3("Dönüş", &euler.x, 0.5f, 0.0f, 0.0f, "%.1f°"))
			transform.setEulerAngles(euler);
		ImGui::DragFloat3("Ölçek", &transform.scale.x, 0.02f);
		const Vector3 world = transform.getWorldPosition();
		ImGui::TextDisabled("dünyada (%.2f, %.2f, %.2f)", world.x, world.y, world.z);
	}
	if (Camera* camera = entity.getComponent<Camera>(); camera && ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::SliderFloat("Görüş açısı", &camera->fieldOfView, 10.0f, 120.0f, "%.0f°", ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloatRange2("Yakın / uzak", &camera->nearClip, &camera->farClip, 0.05f, 0.01f, 5000.0f, "%.2f", "%.0f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::Checkbox("Ana kamera (primary)", &camera->primary);
		ImGui::ColorEdit3("Arka plan", &camera->backgroundColor.r);
	}
	if (Light* light = entity.getComponent<Light>(); light && ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen)) {
		int type = static_cast<int>(light->type);
		if (ImGui::Combo("Tür", &type, "Directional\0Point\0Spot\0"))
			light->type = static_cast<LightType>(type);
		ImGui::ColorEdit3("Renk", &light->color.r);
		ImGui::SliderFloat("Yoğunluk", &light->intensity, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		if (light->type != LightType::Directional)
			ImGui::SliderFloat("Menzil", &light->range, 0.1f, 50.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		if (light->type == LightType::Spot)
			ImGui::SliderFloat("Koni açısı", &light->spotAngle, 1.0f, 179.0f, "%.0f°", ImGuiSliderFlags_AlwaysClamp);
	}
	if (MeshRenderer* renderer = entity.getComponent<MeshRenderer>(); renderer && ImGui::CollapsingHeader("MeshRenderer", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::Checkbox("Çiz", &renderer->enabled);
		AssetManager& assets = Application::get().getAssetManager();
		const GpuMesh* mesh = renderer->mesh.getID().isValid() ? assets.getMesh(renderer->mesh.getID()) : nullptr;
		ImGui::Text("Mesh: %s", renderer->mesh.isValid() ? renderer->mesh.getName().c_str() : "(yok)");
		if (mesh)
			ImGui::TextDisabled("%u üçgen, %zu parça", mesh->indexCount / 3, mesh->submeshes.size());
		else if (renderer->mesh.getID().isValid())
			ImGui::TextDisabled(assets.isLoading(renderer->mesh.getID()) ? "yükleniyor..." : "bulunamadı");
		for (size_t i = 0; i < renderer->materials.size(); ++i) {
			const Material& material = renderer->materials[i];
			ImGui::PushID(static_cast<int>(i));
			if (ImGui::TreeNode("##material", "Materyal %zu: %s", i, material.isValid() ? material.getName().c_str() : "(varsayılan)")) {
				drawMaterialEditor(assets, material.getID());
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}
	// Behaviour'lar
	const entt::registry& registry = SceneHost::getRegistry(*entity.getScene());
	if (const ScriptComponent* scripts = registry.try_get<ScriptComponent>(SceneHost::getHandle(entity))) {
		for (const ScriptInstance& instance : scripts->scripts) {
			if (!instance.behaviour || instance.pendingRemoval)
				continue;
			bool enabled = instance.behaviour->isEnabled();
			ImGui::PushID(instance.behaviour.get());
			if (ImGui::Checkbox("##enabled", &enabled))
				instance.behaviour->setEnabled(enabled);
			ImGui::SameLine();
			ImGui::Text("%s%s", instance.type->name.c_str(), instance.started ? "" : (instance.created ? "  (başlamadı)" : "  (oyun çalışmıyor)"));
			ImGui::PopID();
		}
	}
	ImGui::PopID();
}

// --- Materyal ---

void UI::drawMaterialEditor(AssetManager& assets, UUID material) {
	const MaterialDefinition* current = material.isValid() ? assets.getMaterialDefinition(material) : nullptr;
	const MaterialLayout* layout = current ? assets.getMaterialLayout(material) : nullptr;
	if (!current || !layout) {
		ImGui::TextDisabled(material.isValid() && assets.isLoading(material) ? "yükleniyor..." : "materyal yok");
		return;
	}
	MaterialDefinition definition = *current;
	bool changed = false;

	// Parametreler shader'dan (reflection) gelir: shader'a eklenen bir parametre burada kendiliğinden görünür.
	for (const MaterialParameterInfo& parameter : layout->parameters) {
		const auto it = definition.parameters.find(parameter.name);
		Vector4 value = it != definition.parameters.end() ? it->second : parameter.defaultValue;
		bool edited = false;
		const char* name = parameter.name.c_str();
		switch (parameter.type) {
		case MaterialParameterType::Float: edited = ImGui::DragFloat(name, &value.x, 0.01f); break;
		case MaterialParameterType::Float2: edited = ImGui::DragFloat2(name, &value.x, 0.01f); break;
		case MaterialParameterType::Float3: edited = ImGui::DragFloat3(name, &value.x, 0.01f); break;
		case MaterialParameterType::Float4: edited = ImGui::DragFloat4(name, &value.x, 0.01f); break;
		case MaterialParameterType::Color3: edited = ImGui::ColorEdit3(name, &value.x); break;
		case MaterialParameterType::Color4: edited = ImGui::ColorEdit4(name, &value.x); break;
		case MaterialParameterType::Int:
		case MaterialParameterType::UInt: {
			int integer = static_cast<int>(value.x);
			edited = ImGui::DragInt(name, &integer);
			value.x = static_cast<float>(integer);
			break;
		}
		}
		if (edited) {
			definition.parameters[parameter.name] = value;
			changed = true;
		}
	}
	for (const MaterialTextureInfo& slot : layout->textures) {
		const auto it = definition.textures.find(slot.name);
		const AssetMetadata* texture = it != definition.textures.end() ? assets.getMetadata(it->second) : nullptr;
		ImGui::Text("%s: %s", slot.name.c_str(), texture ? texture->name.c_str() : (it != definition.textures.end() ? "(bulunamadı)" : "-"));
	}
	int alphaMode = static_cast<int>(definition.alphaMode);
	if (ImGui::Combo("Alfa", &alphaMode, "Opaque\0Mask\0Blend\0")) {
		definition.alphaMode = static_cast<AlphaMode>(alphaMode);
		changed = true;
	}
	changed |= ImGui::Checkbox("Çift taraflı", &definition.doubleSided);
	if (changed)
		assets.setMaterialDefinition(material, definition);

	const AssetMetadata* metadata = assets.getMetadata(material);
	if (metadata && metadata->hasFile() && !metadata->parent.isValid()) {
		if (ImGui::SmallButton("Kaydet"))
			assets.saveMaterial(material);
		ImGui::SameLine();
		ImGui::TextDisabled("%s", metadata->path.c_str());
	}
	else if (metadata) {
		ImGui::TextDisabled(metadata->builtin ? "motorun hazır materyali" : (metadata->parent.isValid() ? "modelin parçası (kaydedilmez)" : "kodda oluşturuldu (kaydedilmez)"));
	}
}
