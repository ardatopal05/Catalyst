#pragma once
#include "EditorCamera.h"
#include "Panels/Panel.h"

#include <Catalyst.h>

#include <glm/glm.hpp>
#include <imgui/imgui.h>

namespace Catalyst::Editor {
	// Scene görünümü (roadmap 7.3, 7.4): sahne editör kamerasıyla, debug çizimleriyle (ızgara, ışıklar, kameralar,
	// seçimin sınırları). Çizim EditorLayer::onUpdate'te, panel boyutu bir önceki frame'den.
	class SceneViewPanel final : public Panel {
	public:
		SceneViewPanel();
		void onImGuiRender(EditorContext& context) override;
		void update(EditorContext& context, float deltaTime);
		void render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void destroy(RHI::Device& device);

		EditorCamera& getCamera() { return m_camera; }
		bool isHovered() const { return m_hovered; }
		void focusSelection(EditorContext& context);
	private:
		void addSceneGizmos(EditorContext& context);
		void drawOverlay(EditorContext& context, const ImVec2& imageMin, const ImVec2& imageSize);
		void drawToolbar(EditorContext& context);

		RenderTarget m_target, m_display;
		EditorCamera m_camera;
		glm::mat4 m_viewProjection{ 1.0f };
		ImVec2 m_size{ 0.0f, 0.0f };
		bool m_visible = false, m_hovered = false;
		bool m_showGrid = true, m_showIcons = true;
	};

	// Game görünümü: sahnenin kendi kamerasından (primary), debug çizimleri olmadan. En-boy oranı seçilebilir.
	class GameViewPanel final : public Panel {
	public:
		GameViewPanel();
		void onImGuiRender(EditorContext& context) override;
		void render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList);
		void destroy(RHI::Device& device);
	private:
		RenderTarget m_target, m_display;
		ImVec2 m_size{ 0.0f, 0.0f };
		bool m_visible = false;
		int m_aspect = 0;	// 0: serbest
	};
}
