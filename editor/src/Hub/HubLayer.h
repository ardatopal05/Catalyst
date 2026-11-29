#pragma once
#include "EditorPreferences.h"
#include "Project/Project.h"

#include <Catalyst.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Catalyst::Editor {
	// Şablondan yeni proje (Hub'ın "Yeni Proje"si ve geliştirme testleri aynı yolu kullanır).
	std::optional<Project> createProjectFromTemplate(const std::filesystem::path& location, const std::string& name,
		const std::filesystem::path& templateDirectory, std::string* error);

	// Catalyst Hub (roadmap 7.6): editör proje verilmeden açılınca. Son projeler, "Yeni Proje" (şablondan), "Proje Aç".
	// Proje seçilince editör o projeyle yeni bir süreç olarak açılır ve Hub kapanır (Unity Hub gibi).
	class HubLayer final : public Layer {
	public:
		HubLayer(std::filesystem::path resources, std::filesystem::path templates);
		void onAttach() override;
		void onImGuiRender() override;
	private:
		void openProject(const std::filesystem::path& path);
		void drawProjects();
		void drawNewProjectModal();

		std::filesystem::path m_resources, m_templates;
		EditorPreferences m_preferences;
		std::vector<std::filesystem::path> m_templateList;
		std::string m_newName = "Yeni Oyun";
		std::string m_newLocation;
		int m_template = 0;
		std::string m_error;
		bool m_openNewModal = false;
	};
}
