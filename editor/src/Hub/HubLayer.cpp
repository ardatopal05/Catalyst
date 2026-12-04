#include "Hub/HubLayer.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>

using namespace Catalyst;
using namespace Catalyst::Editor;
namespace fs = std::filesystem;

namespace {
	std::string toUtf8(const fs::path& path) {
		const std::u8string text = path.u8string();
		return std::string(reinterpret_cast<const char*>(text.data()), text.size());
	}

	fs::path fromUtf8(const std::string& text) {
		return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
	}
}

std::optional<Project> Catalyst::Editor::createProjectFromTemplate(const fs::path& location, const std::string& name, const fs::path& templateDirectory,
	std::string* error) {
	if (name.empty() || name.find_first_of("\\/:*?\"<>|") != std::string::npos) {
		if (error)
			*error = "Proje adı boş olamaz ve \\ / : * ? \" < > | içeremez.";
		return std::nullopt;
	}
	return Project::create(location / fromUtf8(name), name, templateDirectory, error);
}

HubLayer::HubLayer(fs::path resources, fs::path templates) : Layer("HubLayer"), m_resources(std::move(resources)), m_templates(std::move(templates)) {}

void HubLayer::onAttach() {
	m_preferences = EditorPreferences::load();
	Gui::loadFonts(m_resources, m_preferences.uiScale);
	Gui::applyTheme(m_preferences.uiScale);
	m_newLocation = toUtf8(Platform::getDocumentsDirectory() / "Catalyst Projects");
	std::error_code ec;
	for (const auto& entry : fs::directory_iterator(m_templates, ec)) {
		if (entry.is_directory(ec) && Project::load(entry.path()))
			m_templateList.push_back(entry.path());
	}
	std::sort(m_templateList.begin(), m_templateList.end());
	Application::get().getWindow().setTitle("Catalyst Hub");
}

void HubLayer::openProject(const fs::path& path) {
	std::string error;
	const std::optional<Project> project = Project::load(path, &error);
	if (!project) {
		m_error = "Proje açılamadı: " + error;
		return;
	}
	m_preferences.addRecent(*project);
	m_preferences.save();
	if (!Platform::launchEditor(project->getFilePath())) {
		m_error = "Editör başlatılamadı.";
		return;
	}
	Application::get().close();
}

void HubLayer::drawProjects() {
	ImGui::SeparatorText("Son projeler");
	if (m_preferences.recentProjects.empty()) {
		ImGui::Spacing();
		Gui::hint("Henüz proje yok. \"Yeni Proje\" ile şablondan bir proje oluşturun ya da \"Proje Aç\" ile var olan bir projenin .cproject dosyasını seçin.");
		return;
	}
	fs::path toRemove;
	if (ImGui::BeginTable("##projects", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY)) {
		ImGui::TableSetupColumn("Ad", ImGuiTableColumnFlags_WidthStretch, 0.28f);
		ImGui::TableSetupColumn("Konum", ImGuiTableColumnFlags_WidthStretch, 0.55f);
		ImGui::TableSetupColumn("Son açılış", ImGuiTableColumnFlags_WidthStretch, 0.17f);
		ImGui::TableHeadersRow();
		for (const RecentProject& project : m_preferences.recentProjects) {
			std::error_code ec;
			const bool exists = fs::exists(project.file, ec);
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::PushID(toUtf8(project.file).c_str());
			if (!exists)
				ImGui::BeginDisabled();
			const std::string label = std::string(ICON_FA_CUBES "  ") + project.name;
			if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)
				&& ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				openProject(project.file);
			if (!exists)
				ImGui::EndDisabled();
			if (ImGui::BeginPopupContextItem("##menu")) {
				if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Aç", nullptr, false, exists))
					openProject(project.file);
				if (ImGui::MenuItem("Explorer'da göster", nullptr, false, exists))
					ShellExecuteW(nullptr, L"open", project.file.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
				if (ImGui::MenuItem(ICON_FA_XMARK "  Listeden kaldır"))
					toRemove = project.file;
				ImGui::EndPopup();
			}
			ImGui::TableSetColumnIndex(1);
			ImGui::TextDisabled("%s%s", toUtf8(project.file.parent_path()).c_str(), exists ? "" : "  (bulunamadı)");
			ImGui::TableSetColumnIndex(2);
			ImGui::TextDisabled("%s", project.lastOpened.c_str());
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	if (!toRemove.empty()) {
		m_preferences.removeRecent(toRemove);
		m_preferences.save();
	}
}

void HubLayer::drawNewProjectModal() {
	if (m_openNewModal) {
		ImGui::OpenPopup("Yeni Proje");
		m_openNewModal = false;
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal("Yeni Proje", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;
	if (Gui::beginProperties("##new")) {
		Gui::property("Ad");
		if (ImGui::IsWindowAppearing())
			ImGui::SetKeyboardFocusHere();
		Gui::inputText("##name", m_newName);
		Gui::property("Konum");
		ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
		Gui::inputText("##location", m_newLocation);
		ImGui::SameLine();
		if (ImGui::Button("...")) {
			if (const std::optional<fs::path> folder = Platform::pickFolder(L"Projenin konumu", fromUtf8(m_newLocation)))
				m_newLocation = toUtf8(*folder);
		}
		Gui::property("Şablon");
		const std::string preview = m_templateList.empty() ? std::string("(boş)") : toUtf8(m_templateList[static_cast<size_t>(m_template)].filename());
		if (ImGui::BeginCombo("##template", preview.c_str())) {
			for (size_t i = 0; i < m_templateList.size(); ++i) {
				if (ImGui::Selectable(toUtf8(m_templateList[i].filename()).c_str(), static_cast<int>(i) == m_template))
					m_template = static_cast<int>(i);
			}
			ImGui::EndCombo();
		}
		Gui::endProperties();
	}
	ImGui::TextDisabled("%s", toUtf8(fromUtf8(m_newLocation) / fromUtf8(m_newName)).c_str());
	if (!m_error.empty())
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", m_error.c_str());
	ImGui::Spacing();
	if (ImGui::Button(ICON_FA_PLUS "  Oluştur ve aç", ImVec2(180.0f, 0.0f))) {
		const fs::path templateDirectory = m_templateList.empty() ? fs::path() : m_templateList[static_cast<size_t>(m_template)];
		std::string error;
		if (const std::optional<Project> project = createProjectFromTemplate(fromUtf8(m_newLocation), m_newName, templateDirectory, &error)) {
			m_error.clear();
			ImGui::CloseCurrentPopup();
			openProject(project->getFilePath());
		}
		else {
			m_error = error;
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("İptal", ImVec2(120.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		m_error.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void HubLayer::onImGuiRender() {
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(viewport->WorkPos);
	ImGui::SetNextWindowSize(viewport->WorkSize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 20.0f));
	ImGui::Begin("##Hub", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();

	ImGui::PushFont(nullptr, ImGui::GetFontSize() * 1.8f);
	ImGui::TextUnformatted(ICON_FA_CUBES "  Catalyst");
	ImGui::PopFont();
	ImGui::TextDisabled("Projelerinizi oluşturun ve açın.");
	ImGui::Spacing();
	if (ImGui::Button(ICON_FA_PLUS "  Yeni Proje", ImVec2(160.0f, 0.0f))) {
		m_error.clear();
		m_openNewModal = true;
	}
	ImGui::SameLine();
	if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Proje Aç...", ImVec2(160.0f, 0.0f))) {
		if (const std::optional<fs::path> file = Platform::pickFile(L"Proje aç", L"Catalyst projesi (*.cproject)", L"*.cproject"))
			openProject(*file);
	}
	if (!m_error.empty() && !ImGui::IsPopupOpen("Yeni Proje"))
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", m_error.c_str());
	ImGui::Spacing();
	drawProjects();
	drawNewProjectModal();
	ImGui::End();
}
