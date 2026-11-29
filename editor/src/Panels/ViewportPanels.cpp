#include "Panels/ViewportPanels.h"
#include "EditorContext.h"
#include "UI/EditorUI.h"
#include "UI/ImGuiTextures.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	RenderTarget::Desc hdrDesc(const char* name) {
		return { SceneRenderer::ColorFormat, SceneRenderer::DepthFormat, name };
	}
	RenderTarget::Desc displayDesc(const char* name) {
		return { RHI::Format::R8G8B8A8_UNorm, RHI::Format::Unknown, name };
	}

	// Entity'nin (ve çocuklarının) dünyadaki sınırları; mesh'i olmayanlarda konumu çevreleyen küçük bir küre.
	bool computeBounds(AssetManager& assets, Entity root, AABB& bounds) {
		bool any = false;
		std::vector<Entity> stack{ root };
		while (!stack.empty()) {
			const Entity entity = stack.back();
			stack.pop_back();
			const MeshRenderer* renderer = entity.getComponent<MeshRenderer>();
			const GpuMesh* mesh = renderer ? assets.getMesh(renderer->mesh.getID()) : nullptr;
			if (mesh && mesh->bounds.isValid()) {
				const AABB world = mesh->bounds.transformed(toGlm(entity.getTransform().getWorldMatrix()));
				if (!any)
					bounds = world;
				else
					bounds.expand(world);
				any = true;
			}
			for (const Entity child : entity.getChildren())
				stack.push_back(child);
		}
		return any;
	}
}

// --- Scene görünümü ---

SceneViewPanel::SceneViewPanel()
	: Panel("Scene", "Sahne", ICON_FA_BORDER_ALL), m_target(hdrDesc("SceneView")), m_display(displayDesc("SceneView.Display")) {}

void SceneViewPanel::destroy(RHI::Device& device) {
	m_target.destroy(device);
	m_display.destroy(device);
}

void SceneViewPanel::focusSelection(EditorContext& context) {
	const std::vector<Entity> selected = context.getSelectedEntities();
	if (selected.empty() || !context.assets)
		return;
	AABB bounds;
	bool any = false;
	for (const Entity entity : selected) {
		AABB entityBounds;
		if (computeBounds(*context.assets, entity, entityBounds)) {
			if (!any)
				bounds = entityBounds;
			else
				bounds.expand(entityBounds);
			any = true;
		}
		else {
			const glm::vec3 position = toGlm(entity.getTransform().getWorldPosition());
			const AABB point{ position - glm::vec3(0.5f), position + glm::vec3(0.5f) };
			if (!any)
				bounds = point;
			else
				bounds.expand(point);
			any = true;
		}
	}
	const glm::vec3 center = bounds.getCenter();
	m_camera.focus(fromGlm(center), glm::length(bounds.getExtents()));
}

void SceneViewPanel::update(EditorContext& context, float deltaTime) {
	if (context.focusRequested) {
		focusSelection(context);
		context.focusRequested = false;
	}
	m_camera.update(deltaTime, m_hovered);
}

void SceneViewPanel::addSceneGizmos(EditorContext& context) {
	if (m_showGrid)
		DebugDraw::grid({ 0.0f, 0.0f, 0.0f }, 40.0f, 1.0f, { 0.32f, 0.32f, 0.36f, 0.55f }, 10);
	const glm::vec4 selectionColor{ 1.0f, 0.62f, 0.15f, 1.0f };
	for (const Entity entity : context.getSelectedEntities()) {
		const Transform& transform = entity.getTransform();
		const glm::vec3 position = toGlm(transform.getWorldPosition()), direction = toGlm(transform.forward());
		if (const Light* light = entity.getComponent<Light>()) {
			const glm::vec4 color = toGlm(light->color);
			if (light->type == LightType::Directional)
				DebugDraw::arrow(position, position + direction * 2.0f, color);
			else if (light->type == LightType::Point)
				DebugDraw::sphere(position, light->range, { color.r, color.g, color.b, 0.5f });
			else {
				DebugDraw::arrow(position, position + direction * light->range, color);
				const float radius = light->range * std::tan(glm::radians(light->spotAngle * 0.5f));
				DebugDraw::circle(position + direction * light->range, direction, radius, { color.r, color.g, color.b, 0.6f });
			}
		}
		if (const Camera* camera = entity.getComponent<Camera>()) {
			Camera preview = *camera;
			preview.farClip = std::min(preview.farClip, 5.0f);
			DebugDraw::frustum(toGlm(preview.getProjectionMatrix(16.0f / 9.0f)) * makeViewMatrix(position, toGlm(transform.getWorldRotation())),
				{ 0.9f, 0.9f, 0.9f, 0.9f });
		}
		AABB bounds;
		if (context.assets && computeBounds(*context.assets, entity, bounds))
			DebugDraw::box(bounds.getCenter(), bounds.getExtents(), selectionColor);
	}
}

void SceneViewPanel::render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList) {
	if (!open || !m_visible || m_size.x < 1.0f || m_size.y < 1.0f || !context.renderer)
		return;
	addSceneGizmos(context);
	const uint32_t width = static_cast<uint32_t>(m_size.x), height = static_cast<uint32_t>(m_size.y);
	m_target.resize(device, width, height);
	m_display.resize(device, width, height);
	const RenderView view = RenderView::create(m_target, m_camera.settings, m_camera.getTransform());
	m_viewProjection = view.getViewProjection();
	context.renderer->render(commandList, context.getActiveScene(), view);
	context.renderer->composite(commandList, m_target.getColor(), m_display.getColor());
}

void SceneViewPanel::drawToolbar(EditorContext& context) {
	const auto modeButton = [&](const char* icon, GizmoMode mode, const char* tooltip) {
		if (Gui::toggleButton(icon, context.gizmoMode == mode, tooltip))
			context.gizmoMode = context.gizmoMode == mode ? GizmoMode::None : mode;
		ImGui::SameLine();
	};
	modeButton(ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT, GizmoMode::Translate, "Taşı (W)");
	modeButton(ICON_FA_ROTATE, GizmoMode::Rotate, "Döndür (E)");
	modeButton(ICON_FA_EXPAND, GizmoMode::Scale, "Ölçekle (R)");
	if (Gui::toggleButton(context.gizmoLocal ? ICON_FA_CUBE " Yerel" : ICON_FA_GLOBE " Dünya", false, "Gizmo eksenleri: yerel / dünya"))
		context.gizmoLocal = !context.gizmoLocal;
	ImGui::SameLine();
	if (Gui::toggleButton(ICON_FA_MAGNET, context.snap, "Yapış (Ctrl basılıyken de)"))
		context.snap = !context.snap;
	ImGui::SameLine();
	if (Gui::toggleButton(ICON_FA_BORDER_ALL, m_showGrid, "Izgara"))
		m_showGrid = !m_showGrid;
	ImGui::SameLine();
	if (Gui::toggleButton(ICON_FA_LIGHTBULB, m_showIcons, "Işık ve kamera ikonları"))
		m_showIcons = !m_showIcons;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.0f);
	ImGui::SliderFloat("##speed", &m_camera.moveSpeed, 0.1f, 100.0f, ICON_FA_VIDEO " %.1f m/s", ImGuiSliderFlags_Logarithmic);
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		ImGui::SetTooltip("Kameranın uçuş hızı (sağ tık basılıyken tekerlekle de değişir)");
}

void SceneViewPanel::drawOverlay(EditorContext& context, const ImVec2& imageMin, const ImVec2& imageSize) {
	if (!m_showIcons)
		return;
	// Işık ve kameralar sahnede ikonla gösterilir; tıklanınca seçilir.
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const float size = ImGui::GetFontSize() * 1.4f;
	Entity clicked;
	const auto project = [&](const glm::vec3& world, ImVec2& screen) {
		const glm::vec4 clip = m_viewProjection * glm::vec4(world, 1.0f);
		if (clip.w <= 0.05f)
			return false;
		const glm::vec3 ndc = glm::vec3(clip) / clip.w;
		screen = ImVec2(imageMin.x + (ndc.x * 0.5f + 0.5f) * imageSize.x, imageMin.y + (0.5f - ndc.y * 0.5f) * imageSize.y);
		return ndc.z >= 0.0f && ndc.z <= 1.0f;
	};
	const auto drawIcon = [&](Entity entity, const char* icon, ImU32 color) {
		ImVec2 screen;
		if (!entity.isActiveInHierarchy() || !project(toGlm(entity.getTransform().getWorldPosition()), screen))
			return;
		const bool selected = context.selection.isSelected(entity.getID());
		const ImVec2 textSize = ImGui::CalcTextSize(icon);
		const float scale = size / ImGui::GetFontSize();
		const ImVec2 position(screen.x - textSize.x * scale * 0.5f, screen.y - textSize.y * scale * 0.5f);
		draw->AddCircleFilled(screen, size * 0.62f, IM_COL32(20, 20, 24, selected ? 200 : 130));
		draw->AddText(ImGui::GetFont(), size, position, selected ? IM_COL32(255, 170, 60, 255) : color, icon);
		const ImVec2 mouse = ImGui::GetMousePos();
		if (m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyAlt
			&& (mouse.x - screen.x) * (mouse.x - screen.x) + (mouse.y - screen.y) * (mouse.y - screen.y) < size * size * 0.4f)
			clicked = entity;
	};
	for (const Entity entity : context.getActiveScene().findEntitiesWith<Light>()) {
		const Light& light = *entity.getComponent<Light>();
		drawIcon(entity, light.type == LightType::Directional ? ICON_FA_SUN : ICON_FA_LIGHTBULB,
			ImGui::GetColorU32(ImVec4(std::max(light.color.r, 0.35f), std::max(light.color.g, 0.35f), std::max(light.color.b, 0.35f), 1.0f)));
	}
	for (const Entity entity : context.getActiveScene().findEntitiesWith<Camera>())
		drawIcon(entity, ICON_FA_VIDEO, IM_COL32(230, 230, 235, 255));
	if (clicked) {
		if (ImGui::GetIO().KeyCtrl)
			context.selection.toggle(clicked.getID());
		else
			context.selection.select(clicked.getID());
	}
}

void SceneViewPanel::onImGuiRender(EditorContext& context) {
	m_visible = false;
	m_hovered = false;
	if (!open)
		return;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
	const bool visible = ImGui::Begin(getTitle(), &open);
	ImGui::PopStyleVar();
	if (!visible) {
		ImGui::End();
		return;
	}
	drawToolbar(context);
	const ImVec2 available = ImGui::GetContentRegionAvail();
	m_size = ImVec2(std::max(available.x, 1.0f), std::max(available.y, 1.0f));
	m_visible = true;
	const ImVec2 imageMin = ImGui::GetCursorScreenPos();
	if (m_display.isValid())
		ImGui::Image(Catalyst::UI::textureRef(m_display.getColor()), m_size);
	else
		ImGui::Dummy(m_size);
	// Kamera hareketi başladıysa fare görünümün dışına çıksa da sürer (EditorCamera).
	m_hovered = ImGui::IsItemHovered();
	drawOverlay(context, imageMin, m_size);

	// Bilgi: sağ altta kamera hızı / kontroller
	const std::string info = context.isPlaying() ? std::string(ICON_FA_PLAY "  Oynatılıyor") : std::string();
	if (!info.empty())
		ImGui::GetWindowDrawList()->AddText(ImVec2(imageMin.x + 8.0f, imageMin.y + 6.0f), IM_COL32(255, 200, 90, 230), info.c_str());
	ImGui::End();
}

// --- Game görünümü ---

GameViewPanel::GameViewPanel()
	: Panel("Game", "Oyun", ICON_FA_GAMEPAD), m_target(hdrDesc("GameView")), m_display(displayDesc("GameView.Display")) {}

void GameViewPanel::destroy(RHI::Device& device) {
	m_target.destroy(device);
	m_display.destroy(device);
}

void GameViewPanel::render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList) {
	if (!open || !m_visible || m_size.x < 1.0f || m_size.y < 1.0f || !context.renderer)
		return;
	const Entity camera = SceneHost::findMainCamera(context.getActiveScene());
	if (!camera)
		return;
	const uint32_t width = static_cast<uint32_t>(m_size.x), height = static_cast<uint32_t>(m_size.y);
	m_target.resize(device, width, height);
	m_display.resize(device, width, height);
	RenderView view = RenderView::fromEntity(m_target, camera);
	view.debugDraw = false;
	context.renderer->render(commandList, context.getActiveScene(), view);
	context.renderer->composite(commandList, m_target.getColor(), m_display.getColor());
}

void GameViewPanel::onImGuiRender(EditorContext& context) {
	m_visible = false;
	if (!open)
		return;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
	const bool visible = ImGui::Begin(getTitle(), &open);
	ImGui::PopStyleVar();
	if (!visible) {
		ImGui::End();
		return;
	}
	static const char* aspects[] = { "Serbest", "16:9", "16:10", "4:3", "1:1" };
	static const float ratios[] = { 0.0f, 16.0f / 9.0f, 16.0f / 10.0f, 4.0f / 3.0f, 1.0f };
	ImGui::SetNextItemWidth(110.0f);
	ImGui::Combo("##aspect", &m_aspect, aspects, IM_ARRAYSIZE(aspects));
	ImGui::SameLine();
	ImGui::TextDisabled("%s", context.isPlaying() ? ICON_FA_PLAY "  oyun çalışıyor" : "oyun duruyor: Play ile başlar");

	const ImVec2 available = ImGui::GetContentRegionAvail();
	ImVec2 size(std::max(available.x, 1.0f), std::max(available.y, 1.0f));
	if (ratios[m_aspect] > 0.0f) {
		// Sabit en-boy oranı: kenarlarda boşluk (letterbox).
		if (size.x / size.y > ratios[m_aspect])
			size.x = size.y * ratios[m_aspect];
		else
			size.y = size.x / ratios[m_aspect];
		ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (available.x - size.x) * 0.5f, ImGui::GetCursorPosY() + (available.y - size.y) * 0.5f));
	}
	m_size = size;
	m_visible = true;
	if (!SceneHost::findMainCamera(context.getActiveScene())) {
		ImGui::Dummy(size);
		const ImVec2 min = ImGui::GetItemRectMin();
		const char* text = ICON_FA_VIDEO "  Sahnede kamera yok: Hiyerarşi > Oluştur > Kamera";
		const ImVec2 textSize = ImGui::CalcTextSize(text);
		ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + (size.x - textSize.x) * 0.5f, min.y + (size.y - textSize.y) * 0.5f),
			ImGui::GetColorU32(ImGuiCol_TextDisabled), text);
	}
	else if (m_display.isValid()) {
		ImGui::Image(Catalyst::UI::textureRef(m_display.getColor()), size);
	}
	else {
		ImGui::Dummy(size);
	}
	ImGui::End();
}
