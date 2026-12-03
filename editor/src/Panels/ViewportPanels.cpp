#include "Panels/ViewportPanels.h"
#include "EditorActions.h"
#include "EditorContext.h"
#include "Animation/AnimationSystem.h"
#include "Audio/AudioEngine.h"
#include "Core/Input/GameInput.h"
#include "UI/EditorUI.h"
#include "UI/ImGuiTextures.h"

#include <imgui/imgui.h>
#include <imguizmo/ImGuizmo.h>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>

#include <cstring>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

namespace {
	// Collider düzenleme tutamacı: yüzün ortası (dünyada) ve dışa doğru yönü.
	struct ColliderHandle {
		glm::vec3 position;
		glm::vec3 direction;
		int axis = 0;
		float sign = 1.0f;
	};

	// Seçili collider'ın tutamaçları; fiziğin kullandığı boyutlarla (bkz. PhysicsWorld::buildShape).
	std::vector<ColliderHandle> colliderHandles(Entity entity, const std::string& type) {
		std::vector<ColliderHandle> handles;
		const Transform& transform = entity.getTransform();
		const glm::vec3 position = toGlm(transform.getWorldPosition());
		const glm::mat3 rotation = glm::mat3_cast(toGlm(transform.getWorldRotation()));
		const glm::vec3 scale = toGlm(transform.getWorldScale());
		const glm::vec3 absScale = glm::abs(scale);
		glm::vec3 center(0.0f), extent(0.0f);
		if (const BoxCollider* box = type == "BoxCollider" ? entity.getComponent<BoxCollider>() : nullptr) {
			center = toGlm(box->center) * scale;
			extent = glm::abs(toGlm(box->size)) * absScale * 0.5f;
		}
		else if (const SphereCollider* sphere = type == "SphereCollider" ? entity.getComponent<SphereCollider>() : nullptr) {
			center = toGlm(sphere->center) * scale;
			extent = glm::vec3(sphere->radius * std::max({ absScale.x, absScale.y, absScale.z }));
		}
		else if (const CapsuleCollider* capsule = type == "CapsuleCollider" ? entity.getComponent<CapsuleCollider>() : nullptr) {
			center = toGlm(capsule->center) * scale;
			const float radius = capsule->radius * std::max(absScale.x, absScale.z);
			extent = glm::vec3(radius, std::max(capsule->height * absScale.y * 0.5f, radius), radius);
		}
		else {
			return handles;
		}
		for (int axis = 0; axis < 3; ++axis) {
			for (const float sign : { 1.0f, -1.0f }) {
				glm::vec3 local = center;
				local[axis] += sign * extent[axis];
				glm::vec3 direction(0.0f);
				direction[axis] = sign;
				handles.push_back({ position + rotation * local, glm::normalize(rotation * direction), axis, sign });
			}
		}
		return handles;
	}

	// Ekran canvas'ındaki bir arayüz öğesi (ya da canvas'ın kendisi): Scene görünümünün arayüz modunda düzenlenir.
	bool isScreenUIElement(Entity entity) {
		if (!entity || (!entity.hasComponent<RectTransform>() && !entity.hasComponent<Canvas>()))
			return false;
		Entity root;
		for (Entity current = entity; current; current = current.getParent())
			if (current.hasComponent<Canvas>())
				root = current;
		return root && root.getComponent<Canvas>()->renderMode == CanvasRenderMode::ScreenSpace;
	}

	glm::mat2 linearPart(const glm::mat3& matrix) {
		return glm::mat2(glm::vec2(matrix[0]), glm::vec2(matrix[1]));
	}

	// Öğenin parent'ının (RectTransform'u olan ilk üstü ya da canvas) yerel uzayından ekrana doğrusal dönüşüm.
	glm::mat2 parentToScreen(const UILayout& layout, Entity entity) {
		for (Entity parent = entity.getParent(); parent; parent = parent.getParent())
			if (const UIElementLayout* element = layout.find(parent))
				return linearPart(layout.canvases[element->canvas].toScreen * element->toCanvas);
		return glm::mat2(1.0f);
	}

	glm::mat2 rotationScale(const RectTransform& rect) {
		const float radians = glm::radians(rect.rotation);
		const float c = std::cos(radians), s = std::sin(radians);
		return glm::mat2(glm::vec2(c, s), glm::vec2(-s, c)) * glm::mat2(glm::vec2(rect.scale.x, 0.0f), glm::vec2(0.0f, rect.scale.y));
	}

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
			const auto add = [&](const AABB& world) {
				if (!world.isValid())
					return;
				if (!any)
					bounds = world;
				else
					bounds.expand(world);
				any = true;
			};
			const MeshRenderer* renderer = entity.getComponent<MeshRenderer>();
			const GpuMesh* mesh = renderer ? assets.getMesh(renderer->mesh.getID()) : nullptr;
			if (mesh && mesh->bounds.isValid())
				add(mesh->bounds.transformed(toGlm(entity.getTransform().getWorldMatrix())));
			// Skin'li mesh: kemiklerin o anki duruşuyla (renderer'ın culling'i gibi).
			if (const SkinnedMeshRenderer* skinned = entity.getComponent<SkinnedMeshRenderer>()) {
				const GpuMesh* skinnedMesh = assets.getMesh(skinned->mesh.getID());
				const std::shared_ptr<const MeshSkin> skin = assets.getMeshSkin(skinned->mesh.getID());
				const glm::mat4 own = toGlm(entity.getTransform().getWorldMatrix());
				if (skinnedMesh && skinnedMesh->bounds.isValid()) {
					AABB world;
					if (skin) {
						std::vector<glm::mat4> matrices;
						AnimationSystem::computeSkinMatrices(*entity.getScene(), *skinned, *skin, own, matrices);
						for (const glm::mat4& matrix : matrices)
							world.expand(skinnedMesh->bounds.transformed(matrix));
					}
					else {
						world = skinnedMesh->bounds.transformed(own);
					}
					add(world);
				}
			}
			for (const Entity child : entity.getChildren())
				stack.push_back(child);
		}
		return any;
	}
}

// --- Scene görünümü ---

SceneViewPanel::SceneViewPanel()
	: Panel("Scene", "Sahne", ICON_FA_BORDER_ALL), m_target(hdrDesc("SceneView")), m_display(displayDesc("SceneView.Display")),
	m_idTarget({ SceneRenderer::EntityIdFormat, SceneRenderer::DepthFormat, "SceneView.EntityIds" }) {}

void SceneViewPanel::destroy(RHI::Device& device) {
	m_target.destroy(device);
	m_display.destroy(device);
	m_idTarget.destroy(device);
	device.destroyBuffer(m_readback);
	m_readback = {};
}

glm::mat4 SceneViewPanel::getViewMatrix() const {
	return makeViewMatrix(toGlm(m_camera.getTransform().position), toGlm(m_camera.getTransform().rotation));
}

glm::mat4 SceneViewPanel::getProjectionMatrix() const {
	return toGlm(m_camera.settings.getProjectionMatrix(m_size.y > 0.0f ? m_size.x / m_size.y : 1.0f));
}

Vector3 SceneViewPanel::groundPoint(const ImVec2& pixel) const {
	const glm::mat4 inverse = glm::inverse(getProjectionMatrix() * getViewMatrix());
	const glm::vec2 ndc(pixel.x / std::max(m_size.x, 1.0f) * 2.0f - 1.0f, 1.0f - pixel.y / std::max(m_size.y, 1.0f) * 2.0f);
	glm::vec4 nearPoint = inverse * glm::vec4(ndc, 0.0f, 1.0f), farPoint = inverse * glm::vec4(ndc, 1.0f, 1.0f);
	nearPoint /= nearPoint.w;
	farPoint /= farPoint.w;
	const glm::vec3 direction = glm::normalize(glm::vec3(farPoint - nearPoint));
	if (std::abs(direction.y) > 1.0e-4f) {
		const float t = -nearPoint.y / direction.y;
		if (t > 0.0f && t < 500.0f)
			return fromGlm(glm::vec3(nearPoint) + direction * t);
	}
	return m_camera.getPivot();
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
		if (m_uiMode)
			m_uiFitPending = true;	// arayüz görünümünde F: oyun görüntüsü görünüme sığar
		else
			focusSelection(context);
		context.focusRequested = false;
	}
	m_camera.update(deltaTime, m_hovered && !m_uiMode);
}

void SceneViewPanel::setUIMode(bool enabled) {
	if (enabled && !m_uiMode)
		m_uiFitPending = true;
	m_uiMode = enabled;
	m_uiDrag.reset();
	m_uiPanning = false;
}

void SceneViewPanel::fitUIView(glm::vec2 screen) {
	const glm::vec2 view(m_size.x, m_size.y);
	if (screen.x < 1.0f || screen.y < 1.0f || view.x < 1.0f || view.y < 1.0f)
		return;
	const float margin = 48.0f;
	m_uiZoom = std::max(std::min((view.x - margin) / screen.x, (view.y - margin) / screen.y), 0.02f);
	m_uiPan = (view - screen * m_uiZoom) * 0.5f;
}

void SceneViewPanel::drawUIMode(EditorContext& context, const ImVec2& imageMin) {
	Scene& scene = context.getActiveScene();
	const glm::vec2 screen = GameInput::getScreenSize();
	if (m_uiFitPending || screen != m_uiScreen) {
		fitUIView(screen);
		m_uiFitPending = false;
	}
	m_uiScreen = screen;
	UILayout layout;
	UISystem::computeLayout(scene, screen, layout);

	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImGuiIO& io = ImGui::GetIO();
	const glm::vec2 origin(imageMin.x, imageMin.y);
	const auto toView = [&](glm::vec2 point) {
		const glm::vec2 view = origin + uiScreenToView(point);
		return ImVec2(view.x, view.y);
	};
	const glm::vec2 mouseView = glm::vec2(io.MousePos.x, io.MousePos.y) - origin;
	const glm::vec2 mouseScreen = uiViewToScreen(mouseView);

	// Çerçevenin dışı karartılır: oyunda görünen alan belli olsun (koyu paneller de arka plandan ayrılır).
	{
		const ImVec2 viewMin = imageMin, viewMax(imageMin.x + m_size.x, imageMin.y + m_size.y);
		const ImVec2 frameMin = toView({ 0.0f, 0.0f }), frameMax = toView(screen);
		const float left = std::clamp(frameMin.x, viewMin.x, viewMax.x), right = std::clamp(frameMax.x, viewMin.x, viewMax.x);
		const float top = std::clamp(frameMin.y, viewMin.y, viewMax.y), bottom = std::clamp(frameMax.y, viewMin.y, viewMax.y);
		const ImU32 shade = IM_COL32(0, 0, 0, 100);
		draw->AddRectFilled(viewMin, ImVec2(viewMax.x, top), shade);
		draw->AddRectFilled(ImVec2(viewMin.x, bottom), viewMax, shade);
		draw->AddRectFilled(ImVec2(viewMin.x, top), ImVec2(left, bottom), shade);
		draw->AddRectFilled(ImVec2(right, top), ImVec2(viewMax.x, bottom), shade);
	}
	// Oyun görüntüsünün çerçevesi.
	draw->AddRect(toView({ 0.0f, 0.0f }), toView(screen), IM_COL32(190, 195, 210, 170), 0.0f, 1.5f);
	const std::string frameLabel = std::format("{} x {}  (Oyun görünümü)", static_cast<int>(screen.x), static_cast<int>(screen.y));
	const ImVec2 labelPosition = toView({ 0.0f, 0.0f });
	draw->AddText(ImVec2(labelPosition.x, std::max(labelPosition.y - ImGui::GetTextLineHeight() - 2.0f, imageMin.y + 2.0f)), IM_COL32(190, 195, 210, 200),
		frameLabel.c_str());

	// Yakınlaştırma (tekerlek, imlecin olduğu nokta sabit) ve kaydırma (orta ya da sağ tuşla sürükle).
	if (m_hovered && io.MouseWheel != 0.0f && !m_uiDrag) {
		const float zoom = std::clamp(m_uiZoom * std::pow(1.15f, io.MouseWheel), 0.02f, 16.0f);
		m_uiPan = mouseView - mouseScreen * zoom;
		m_uiZoom = zoom;
	}
	if (m_hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
		m_uiPanning = true;
	if (m_uiPanning) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right))
			m_uiPan += glm::vec2(io.MouseDelta.x, io.MouseDelta.y);
		else
			m_uiPanning = false;
	}

	const auto outline = [&](const std::array<glm::vec2, 4>& corners, ImU32 color, float thickness) {
		for (int i = 0; i < 4; ++i)
			draw->AddLine(toView(corners[i]), toView(corners[(i + 1) % 4]), color, thickness);
	};

	// Fare altındaki öğe (ince çerçeve).
	const Entity selected = context.getPrimarySelection();
	const Entity hovered = m_hovered && !m_uiDrag && !m_uiPanning ? UISystem::hitTest(layout, mouseScreen, UISystem::PickMode::AnyGraphic) : Entity();
	if (hovered && hovered != selected) {
		if (const UIElementLayout* element = layout.find(hovered))
			if (const auto corners = UISystem::getScreenCorners(layout, *element))
				outline(*corners, IM_COL32(120, 180, 255, 150), 1.0f);
	}

	// Seçili öğe: çerçeve, anchor'lar, pivot ve boyut tutamaçları.
	struct Handle {
		int x, y;
		glm::vec2 position;
	};
	std::vector<Handle> handles;
	const UIElementLayout* selectedElement = selected ? layout.find(selected) : nullptr;
	if (selectedElement && layout.canvases[selectedElement->canvas].worldSpace)
		selectedElement = nullptr;
	if (selectedElement) {
		const auto corners = UISystem::getScreenCorners(layout, *selectedElement);
		outline(*corners, IM_COL32(255, 160, 50, 255), 2.0f);
		const RectTransform* rect = selected.getComponent<RectTransform>();
		if (rect && !selected.hasComponent<Canvas>()) {
			const glm::vec2 edges[4] = { (corners->at(0) + corners->at(1)) * 0.5f, (corners->at(1) + corners->at(2)) * 0.5f,
				(corners->at(2) + corners->at(3)) * 0.5f, (corners->at(3) + corners->at(0)) * 0.5f };
			handles = { { -1, -1, corners->at(0) }, { 1, -1, corners->at(1) }, { 1, 1, corners->at(2) }, { -1, 1, corners->at(3) },
				{ 0, -1, edges[0] }, { 1, 0, edges[1] }, { 0, 1, edges[2] }, { -1, 0, edges[3] } };
			// Pivot (daire) ve anchor'lar (parent'ın üstündeki küçük üçgenler).
			const glm::mat3 toScreen = layout.canvases[selectedElement->canvas].toScreen * selectedElement->toCanvas;
			const glm::vec2 pivot = UISystem::transformPoint(toScreen, toGlm(rect->pivot) * selectedElement->size);
			draw->AddCircle(toView(pivot), 5.0f, IM_COL32(80, 200, 255, 255), 12, 2.0f);
			for (Entity parent = selected.getParent(); parent; parent = parent.getParent()) {
				const UIElementLayout* parentElement = layout.find(parent);
				if (!parentElement)
					continue;
				const glm::mat3 parentMatrix = layout.canvases[parentElement->canvas].toScreen * parentElement->toCanvas;
				for (const glm::vec2 anchor : { glm::vec2(rect->anchorMin.x, rect->anchorMin.y), glm::vec2(rect->anchorMax.x, rect->anchorMin.y),
					glm::vec2(rect->anchorMax.x, rect->anchorMax.y), glm::vec2(rect->anchorMin.x, rect->anchorMax.y) }) {
					const ImVec2 point = toView(UISystem::transformPoint(parentMatrix, anchor * parentElement->size));
					draw->AddTriangleFilled(ImVec2(point.x, point.y - 6.0f), ImVec2(point.x - 5.0f, point.y + 4.0f), ImVec2(point.x + 5.0f, point.y + 4.0f),
						IM_COL32(240, 240, 245, 220));
				}
				break;
			}
			for (const Handle& handle : handles) {
				const ImVec2 point = toView(handle.position);
				draw->AddRectFilled(ImVec2(point.x - 4.0f, point.y - 4.0f), ImVec2(point.x + 4.0f, point.y + 4.0f), IM_COL32(255, 255, 255, 255));
				draw->AddRect(ImVec2(point.x - 4.0f, point.y - 4.0f), ImVec2(point.x + 4.0f, point.y + 4.0f), IM_COL32(255, 140, 30, 255));
			}
		}
	}

	// Tutamaç altında imleç: boyutlandırma okları.
	int hoveredHandle = -1;
	for (size_t i = 0; i < handles.size(); ++i) {
		const ImVec2 point = toView(handles[i].position);
		if (std::abs(io.MousePos.x - point.x) <= 7.0f && std::abs(io.MousePos.y - point.y) <= 7.0f)
			hoveredHandle = static_cast<int>(i);
	}
	const auto resizeCursor = [](int x, int y) {
		if (x == 0)
			return ImGuiMouseCursor_ResizeNS;
		if (y == 0)
			return ImGuiMouseCursor_ResizeEW;
		return x == y ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW;
	};
	if (m_hovered && hoveredHandle >= 0 && context.isEditing())
		ImGui::SetMouseCursor(resizeCursor(handles[hoveredHandle].x, handles[hoveredHandle].y));

	// Tıklama: tutamaçta boyutlandırma, öğede seçim (ve sürükleyince taşıma), boşlukta seçimi bırakma.
	const auto beginDrag = [&](Entity entity, int handleX, int handleY) {
		const RectTransform* rect = entity.getComponent<RectTransform>();
		const UIElementLayout* element = layout.find(entity);
		if (!rect || !element || entity.hasComponent<Canvas>() || !context.isEditing())
			return;
		UIDrag drag;
		drag.entity = entity.getID();
		drag.handleX = handleX;
		drag.handleY = handleY;
		drag.mouseStart = io.MousePos;
		drag.start = *rect;
		drag.startSize = element->size;
		drag.parentToScreen = parentToScreen(layout, entity);
		drag.before = captureComponent(entity, { "RectTransform" });
		m_uiDrag = drag;
	};
	if (m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !m_uiPanning) {
		if (hoveredHandle >= 0) {
			beginDrag(selected, handles[hoveredHandle].x, handles[hoveredHandle].y);
		}
		else if (hovered) {
			if (io.KeyCtrl) {
				context.selection.toggle(hovered.getID());
			}
			else {
				if (hovered != selected)
					context.selection.select(hovered.getID());
				beginDrag(hovered, 0, 0);
			}
		}
		else if (!io.KeyCtrl) {
			context.selection.clear();
		}
	}

	if (!m_uiDrag)
		return;
	const Entity entity = scene.findByID(m_uiDrag->entity);
	RectTransform* rect = entity ? entity.getComponent<RectTransform>() : nullptr;
	if (!rect || !context.isEditing()) {
		m_uiDrag.reset();
		return;
	}
	UIDrag& drag = *m_uiDrag;
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		const glm::vec2 deltaView(io.MousePos.x - drag.mouseStart.x, io.MousePos.y - drag.mouseStart.y);
		if (!drag.moved && glm::length(deltaView) < 3.0f)
			return;	// tıklama sürükleme değil
		drag.moved = true;
		if (drag.handleX != 0 || drag.handleY != 0)
			ImGui::SetMouseCursor(resizeCursor(drag.handleX, drag.handleY));
		// Fare hareketi parent'ın uzayına (canvas ölçeği ve üstlerin dönüşü / ölçeği hesaba katılır).
		const glm::mat2 toParent = std::abs(glm::determinant(drag.parentToScreen)) > 1.0e-8f ? glm::inverse(drag.parentToScreen) : glm::mat2(1.0f);
		const glm::vec2 deltaParent = toParent * (deltaView / m_uiZoom);
		if (drag.handleX == 0 && drag.handleY == 0) {
			rect->position = { std::round(drag.start.position.x + deltaParent.x), std::round(drag.start.position.y + deltaParent.y) };
		}
		else {
			// Boyutlandırma öğenin kendi eksenlerinde; tutulan kenarın karşısı yerinde kalır (pivot ona göre kayar).
			const glm::mat2 own = rotationScale(drag.start);
			const glm::vec2 local = std::abs(glm::determinant(own)) > 1.0e-8f ? glm::inverse(own) * deltaParent : deltaParent;
			glm::vec2 grow(static_cast<float>(drag.handleX) * local.x, static_cast<float>(drag.handleY) * local.y);
			grow = glm::round(glm::max(grow, -drag.startSize + 1.0f));
			glm::vec2 shift(0.0f);
			const glm::vec2 pivot = toGlm(drag.start.pivot);
			for (int axis = 0; axis < 2; ++axis) {
				const int side = axis == 0 ? drag.handleX : drag.handleY;
				if (side > 0)
					shift[axis] = pivot[axis] * grow[axis];
				else if (side < 0)
					shift[axis] = -(1.0f - pivot[axis]) * grow[axis];
			}
			const glm::vec2 moved = own * shift;
			rect->size = { drag.start.size.x + grow.x, drag.start.size.y + grow.y };
			rect->position = { drag.start.position.x + moved.x, drag.start.position.y + moved.y };
		}
		return;
	}
	// Bırakıldı: tek undo adımı.
	if (drag.moved) {
		const std::string after = captureComponent(entity, { "RectTransform" });
		if (after != drag.before)
			context.execute(std::make_unique<ComponentDataCommand>(drag.handleX == 0 && drag.handleY == 0 ? "Arayüz: taşı" : "Arayüz: boyutlandır",
				entity.getID(), ComponentRef{ "RectTransform" }, drag.before, after));
	}
	m_uiDrag.reset();
}

void SceneViewPanel::drawColliders(EditorContext& context, Entity entity) {
	// Seçili nesnenin fizik şekilleri (Unity'deki yeşil çizgiler); trigger'lar sarı. Boyutlar fiziğin kullandığıyla aynı:
	// dünya ölçeğiyle çarpılmış, nesnenin konumu ve dönüşüyle.
	const Transform& transform = entity.getTransform();
	const Vector3 scale = transform.getWorldScale();
	const glm::vec3 absScale(std::abs(scale.x), std::abs(scale.y), std::abs(scale.z));
	const glm::mat4 pose = glm::translate(glm::mat4(1.0f), toGlm(transform.getWorldPosition())) * glm::mat4_cast(toGlm(transform.getWorldRotation()));
	const auto color = [](bool trigger) { return trigger ? glm::vec4(0.95f, 0.85f, 0.30f, 0.9f) : glm::vec4(0.35f, 0.95f, 0.45f, 0.9f); };
	const auto offset = [&](const Vector3& center) { return glm::vec3(center.x * scale.x, center.y * scale.y, center.z * scale.z); };
	if (const BoxCollider* box = entity.getComponent<BoxCollider>()) {
		const glm::vec3 size = glm::max(glm::abs(toGlm(box->size)) * absScale, glm::vec3(0.01f));
		DebugDraw::box(pose * glm::translate(glm::mat4(1.0f), offset(box->center)) * glm::scale(glm::mat4(1.0f), size), color(box->isTrigger));
	}
	if (const SphereCollider* sphere = entity.getComponent<SphereCollider>()) {
		const float radius = sphere->radius * std::max({ absScale.x, absScale.y, absScale.z });
		const glm::vec3 center = glm::vec3(pose * glm::vec4(offset(sphere->center), 1.0f));
		DebugDraw::sphere(center, radius, color(sphere->isTrigger), 24);
	}
	if (const CapsuleCollider* capsule = entity.getComponent<CapsuleCollider>()) {
		const float radius = capsule->radius * std::max(absScale.x, absScale.z);
		const float half = std::max(capsule->height * absScale.y * 0.5f - radius, 0.0f);
		const glm::vec3 center = offset(capsule->center);
		const glm::vec4 lineColor = color(capsule->isTrigger);
		const auto world = [&](const glm::vec3& local) { return glm::vec3(pose * glm::vec4(center + local, 1.0f)); };
		DebugDraw::sphere(world(glm::vec3(0.0f, half, 0.0f)), radius, lineColor, 24);
		DebugDraw::sphere(world(glm::vec3(0.0f, -half, 0.0f)), radius, lineColor, 24);
		for (const glm::vec3 side : { glm::vec3(radius, 0.0f, 0.0f), glm::vec3(-radius, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, radius), glm::vec3(0.0f, 0.0f, -radius) })
			DebugDraw::line(world(side + glm::vec3(0.0f, half, 0.0f)), world(side - glm::vec3(0.0f, half, 0.0f)), lineColor);
	}
	if (const MeshCollider* meshCollider = entity.getComponent<MeshCollider>(); meshCollider && context.assets) {
		// Mesh'in üçgenleri (büyük mesh'lerde yalnızca sınır kutusu). Dışbükey şekil fizikte mesh'i sarar; çizim yaklaşık.
		UUID meshID = meshCollider->mesh.getID();
		if (!meshID.isValid()) {
			if (const MeshRenderer* renderer = entity.getComponent<MeshRenderer>())
				meshID = renderer->mesh.getID();
		}
		const std::shared_ptr<const CollisionMesh> mesh = meshID.isValid() ? context.assets->getCollisionMesh(meshID) : nullptr;
		if (mesh) {
			const glm::mat4 world = toGlm(transform.getWorldMatrix());
			const glm::vec4 lineColor = color(meshCollider->isTrigger);
			constexpr size_t MaxTriangles = 8192;
			if (mesh->indices.size() / 3 <= MaxTriangles) {
				const auto point = [&](uint32_t index) { return glm::vec3(world * glm::vec4(mesh->positions[index], 1.0f)); };
				for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
					const uint32_t a = mesh->indices[i], b = mesh->indices[i + 1], c = mesh->indices[i + 2];
					if (a >= mesh->positions.size() || b >= mesh->positions.size() || c >= mesh->positions.size())
						continue;
					DebugDraw::line(point(a), point(b), lineColor);
					DebugDraw::line(point(b), point(c), lineColor);
					DebugDraw::line(point(c), point(a), lineColor);
				}
			}
			else {
				AABB local;
				for (const glm::vec3& p : mesh->positions)
					local.expand(p);
				const AABB bounds = local.transformed(world);
				DebugDraw::box(bounds.getCenter(), bounds.getExtents(), lineColor);
			}
		}
	}
}

std::optional<ImVec2> SceneViewPanel::projectToPixel(const glm::vec3& world) const {
	const glm::vec4 clip = m_viewProjection * glm::vec4(world, 1.0f);
	if (clip.w <= 1.0e-4f)
		return std::nullopt;
	const glm::vec3 ndc = glm::vec3(clip) / clip.w;
	return ImVec2((ndc.x * 0.5f + 0.5f) * m_size.x, (0.5f - ndc.y * 0.5f) * m_size.y);
}

void SceneViewPanel::drawColliderHandles(EditorContext& context, const ImVec2& imageMin) {
	if (context.colliderEdit.empty()) {
		m_colliderDrag.reset();
		return;
	}
	const Entity primary = context.getPrimarySelection();
	const std::string type = context.colliderEdit;
	const bool hasCollider = primary && ((type == "BoxCollider" && primary.hasComponent<BoxCollider>())
		|| (type == "SphereCollider" && primary.hasComponent<SphereCollider>()) || (type == "CapsuleCollider" && primary.hasComponent<CapsuleCollider>()));
	const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && (m_hovered || ImGui::IsWindowFocused());
	if (!hasCollider || primary.getID() != context.colliderEditEntity || context.selection.getEntities().size() != 1 || cancel) {
		// Seçim değişti, collider silindi ya da Escape: düzenleme biter.
		context.colliderEdit.clear();
		context.colliderEditEntity = UUID::invalid();
		m_colliderDrag.reset();
		return;
	}

	const std::vector<ColliderHandle> handles = colliderHandles(primary, type);
	const ImGuiIO& io = ImGui::GetIO();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	int hovered = -1;
	float best = 9.0f * 9.0f;
	std::vector<std::optional<ImVec2>> screen(handles.size());
	for (size_t i = 0; i < handles.size(); ++i) {
		const std::optional<ImVec2> pixel = worldToPixel(fromGlm(handles[i].position));
		if (!pixel)
			continue;
		screen[i] = ImVec2(imageMin.x + pixel->x, imageMin.y + pixel->y);
		const float dx = io.MousePos.x - screen[i]->x, dy = io.MousePos.y - screen[i]->y;
		if (!m_colliderDrag && m_hovered && !m_camera.isControlling() && dx * dx + dy * dy < best) {
			best = dx * dx + dy * dy;
			hovered = static_cast<int>(i);
		}
	}
	for (size_t i = 0; i < handles.size(); ++i) {
		if (!screen[i])
			continue;
		const bool active = (m_colliderDrag && m_colliderDrag->handle == static_cast<int>(i)) || hovered == static_cast<int>(i);
		draw->AddCircleFilled(*screen[i], active ? 6.5f : 5.0f, active ? IM_COL32(255, 235, 120, 255) : IM_COL32(90, 240, 110, 255));
		draw->AddCircle(*screen[i], active ? 6.5f : 5.0f, IM_COL32(20, 40, 20, 220), 0, 1.5f);
	}

	// Sürükleme başlangıcı: tutamacın ekseninin ekrandaki karşılığı (bir birim) bir kez hesaplanır.
	if (!m_colliderDrag && hovered >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
		const ColliderHandle& handle = handles[hovered];
		const glm::vec3 eye = toGlm(m_camera.getTransform().position);
		const float axisLength = std::max(glm::length(handle.position - eye) * 0.1f, 0.01f);
		const std::optional<ImVec2> from = projectToPixel(handle.position);
		const std::optional<ImVec2> to = projectToPixel(handle.position + handle.direction * axisLength);
		if (from && to) {
			ColliderDrag drag;
			drag.handle = hovered;
			drag.mouseStart = io.MousePos;
			drag.axisPixels = ImVec2(to->x - from->x, to->y - from->y);
			drag.axisLength = axisLength;
			drag.before = captureComponent(primary, { type });
			if (const BoxCollider* box = primary.getComponent<BoxCollider>(); box && type == "BoxCollider") {
				drag.size = box->size;
				drag.center = box->center;
			}
			if (const SphereCollider* sphere = primary.getComponent<SphereCollider>(); sphere && type == "SphereCollider")
				drag.radius = sphere->radius;
			if (const CapsuleCollider* capsule = primary.getComponent<CapsuleCollider>(); capsule && type == "CapsuleCollider") {
				drag.radius = capsule->radius;
				drag.height = capsule->height;
			}
			m_colliderDrag = drag;
			m_iconClicked = true;	// bu tık seçim değil
		}
	}
	if (!m_colliderDrag)
		return;

	if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		// Farenin tutamaç ekseni boyunca gittiği yol (dünya birimi): dışarı doğru pozitif.
		const ColliderDrag& drag = *m_colliderDrag;
		const ColliderHandle& handle = handles[drag.handle];
		const float axisSquared = drag.axisPixels.x * drag.axisPixels.x + drag.axisPixels.y * drag.axisPixels.y;
		if (axisSquared < 1.0f)
			return;	// eksen kameraya bakıyor: sürüklenemez
		const ImVec2 delta(io.MousePos.x - drag.mouseStart.x, io.MousePos.y - drag.mouseStart.y);
		float distance = (delta.x * drag.axisPixels.x + delta.y * drag.axisPixels.y) / axisSquared * drag.axisLength;
		if (context.snap || io.KeyCtrl)
			distance = std::round(distance / context.snapTranslate) * context.snapTranslate;
		const glm::vec3 scale = toGlm(primary.getTransform().getWorldScale());
		const float axisScale = std::max(std::abs(scale[handle.axis]), 1.0e-4f);
		const glm::vec3 absScale = glm::abs(scale);
		if (BoxCollider* box = primary.getComponent<BoxCollider>(); box && type == "BoxCollider") {
			// Karşı yüz yerinde kalır: boy uzar, merkez yarısı kadar kayar.
			const float startSize = std::abs(drag.size[handle.axis]);
			const float newSize = std::max(startSize + distance / axisScale, 0.001f);
			const float moved = (newSize - startSize) * axisScale;
			Vector3 size = drag.size, center = drag.center;
			float* sizeAxis = handle.axis == 0 ? &size.x : handle.axis == 1 ? &size.y : &size.z;
			float* centerAxis = handle.axis == 0 ? &center.x : handle.axis == 1 ? &center.y : &center.z;
			*sizeAxis = newSize;
			if (std::abs(scale[handle.axis]) > 1.0e-4f)
				*centerAxis += handle.sign * moved * 0.5f / scale[handle.axis];
			box->size = size;
			box->center = center;
		}
		else if (SphereCollider* sphere = primary.getComponent<SphereCollider>(); sphere && type == "SphereCollider") {
			const float maxScale = std::max({ absScale.x, absScale.y, absScale.z, 1.0e-4f });
			sphere->radius = std::max(drag.radius + distance / maxScale, 0.001f);
		}
		else if (CapsuleCollider* capsule = primary.getComponent<CapsuleCollider>(); capsule && type == "CapsuleCollider") {
			// Yükseklik iki ucu birlikte (merkez sabit), yan tutamaçlar yarıçapı değiştirir.
			if (handle.axis == 1)
				capsule->height = std::max(drag.height + 2.0f * distance / std::max(absScale.y, 1.0e-4f), 0.0f);
			else
				capsule->radius = std::max(drag.radius + distance / std::max({ absScale.x, absScale.z, 1.0e-4f }), 0.001f);
		}
		return;
	}
	// Bırakıldı: tek undo adımı (Play'de doğrudan uygulanmış olur, Stop'ta atılır).
	const std::string after = captureComponent(primary, { type });
	if (after != m_colliderDrag->before && context.isEditing())
		context.execute(std::make_unique<ComponentDataCommand>("Collider boyutu", primary.getID(), ComponentRef{ type }, m_colliderDrag->before, after));
	m_colliderDrag.reset();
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
			// Render'ın kullandığı değerler (bir script geçersiz değer vermiş olabilir): menzil negatif değil, açı 1..179.
			const float range = std::max(light->range, 0.0f);
			const float spotAngle = std::clamp(light->spotAngle, 1.0f, 179.0f);
			if (light->type == LightType::Directional)
				DebugDraw::arrow(position, position + direction * 2.0f, color);
			else if (light->type == LightType::Point)
				DebugDraw::sphere(position, range, { color.r, color.g, color.b, 0.5f });
			else {
				DebugDraw::arrow(position, position + direction * range, color);
				const float radius = range * std::tan(glm::radians(spotAngle * 0.5f));
				DebugDraw::circle(position + direction * range, direction, radius, { color.r, color.g, color.b, 0.6f });
			}
		}
		// Skin'li mesh: iskelet (her kemikten, kemik olan parent'ına çizgi; uçlarda küçük küreler).
		if (const SkinnedMeshRenderer* skinned = entity.getComponent<SkinnedMeshRenderer>()) {
			const glm::vec4 boneColor{ 0.95f, 0.85f, 0.35f, 0.9f };
			for (const Entity bone : skinned->bones) {
				if (!bone.isValid())
					continue;
				const glm::vec3 at = toGlm(bone.getTransform().getWorldPosition());
				DebugDraw::sphere(at, 0.03f, boneColor);
				const Entity parent = bone.getParent();
				if (parent && std::find(skinned->bones.begin(), skinned->bones.end(), parent) != skinned->bones.end())
					DebugDraw::line(toGlm(parent.getTransform().getWorldPosition()), at, boneColor);
			}
		}
		// 3D ses kaynağı: tam sesin bittiği (minDistance) ve azalmanın bittiği (maxDistance) mesafeler.
		if (const AudioSource* source = entity.getComponent<AudioSource>(); source && source->spatial) {
			const float minimum = std::max(source->minDistance, 0.01f);
			DebugDraw::sphere(position, minimum, { 0.45f, 0.75f, 1.0f, 0.9f });
			DebugDraw::sphere(position, std::max(source->maxDistance, minimum), { 0.45f, 0.75f, 1.0f, 0.35f });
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
		// Seçim kutusundan sonra: aynı kenarlarda (küp gibi) collider'ın yeşili görünsün.
		drawColliders(context, entity);
	}
}

void SceneViewPanel::render(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList) {
	if (!open || !m_visible || m_size.x < 1.0f || m_size.y < 1.0f || !context.renderer)
		return;
	if (m_uiMode) {
		// Arayüz görünümü: düz gri zemin, üstünde ekran canvas'ları (kaydırma ve yakınlaştırmayla).
		m_display.resize(device, static_cast<uint32_t>(m_size.x), static_cast<uint32_t>(m_size.y));
		RHI::RenderingInfo rendering;
		rendering.colorAttachments = { { .texture = m_display.getColor(), .loadOp = RHI::LoadOp::Clear, .clearColor = { 0.2f, 0.21f, 0.235f, 1.0f } } };
		commandList.beginRendering(rendering);
		commandList.endRendering();
		glm::mat3 view(1.0f);
		view[0][0] = view[1][1] = m_uiZoom;
		view[2] = glm::vec3(m_uiPan, 1.0f);
		const glm::vec2 screen = m_uiScreen.x >= 1.0f ? m_uiScreen : GameInput::getScreenSize();
		context.renderer->renderUI(commandList, context.getActiveScene(), m_display.getColor(), screen, view);
		return;
	}
	addSceneGizmos(context);
	const uint32_t width = static_cast<uint32_t>(m_size.x), height = static_cast<uint32_t>(m_size.y);
	m_target.resize(device, width, height);
	m_display.resize(device, width, height);
	const RenderView view = RenderView::create(m_target, m_camera.settings, m_camera.getTransform());
	m_viewProjection = view.getViewProjection();
	context.renderer->render(commandList, context.getActiveScene(), view);
	context.renderer->composite(commandList, m_target.getColor(), m_display.getColor());
	processPick(context, device, commandList);
}

void SceneViewPanel::processPick(EditorContext& context, RHI::Device& device, RHI::CommandList& commandList) {
	if (!m_pick)
		return;
	if (!m_readback.isValid()) {
		m_readback = device.createBuffer({ .size = 16, .usage = RHI::BufferUsage::CopyDst, .memory = RHI::MemoryType::Readback,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads, .debugName = "SceneView.PickReadback" });
	}
	if (!m_pick->issued) {
		// Kimlikler bu frame çizilir ve tıklanan piksel okuma buffer'ına kopyalanır.
		m_idTarget.resize(device, m_target.getWidth(), m_target.getHeight());
		const RenderView view = RenderView::create(m_idTarget, m_camera.settings, m_camera.getTransform());
		context.renderer->renderEntityIds(commandList, context.getActiveScene(), view);
		const uint32_t x = std::min(m_pick->x, m_idTarget.getWidth() - 1), y = std::min(m_pick->y, m_idTarget.getHeight() - 1);
		commandList.copyTextureToBuffer(m_idTarget.getColor(), 0, { x, y, 1, 1 }, m_readback);
		m_pick->issued = true;
		m_pick->frame = device.getFrameNumber();
		return;
	}
	// GPU o frame'i bitirdi mi? (en fazla MaxFramesInFlight frame sonra)
	if (device.getFrameNumber() < m_pick->frame + RHI::MaxFramesInFlight)
		return;
	uint32_t id = 0;
	if (device.readBuffer(m_readback, std::as_writable_bytes(std::span(&id, 1))))
		applyPick(context, id, *m_pick);
	m_pick.reset();
}

void SceneViewPanel::requestPick(const ImVec2& pixel, UUID material) {
	PickRequest request;
	request.x = static_cast<uint32_t>(std::max(0.0f, pixel.x));
	request.y = static_cast<uint32_t>(std::max(0.0f, pixel.y));
	request.material = material;
	m_pick = request;
}

std::optional<ImVec2> SceneViewPanel::worldToPixel(const Vector3& world) const {
	const glm::vec4 clip = m_viewProjection * glm::vec4(toGlm(world), 1.0f);
	if (clip.w <= 1.0e-4f)
		return std::nullopt;
	const glm::vec3 ndc = glm::vec3(clip) / clip.w;
	if (ndc.x < -1.0f || ndc.x > 1.0f || ndc.y < -1.0f || ndc.y > 1.0f || ndc.z < 0.0f || ndc.z > 1.0f)
		return std::nullopt;
	return ImVec2((ndc.x * 0.5f + 0.5f) * m_size.x, (0.5f - ndc.y * 0.5f) * m_size.y);
}

void SceneViewPanel::applyPick(EditorContext& context, uint32_t id, const PickRequest& request) {
	Scene& scene = context.getActiveScene();
	const Entity entity = id != 0 ? SceneHost::makeEntity(scene, static_cast<entt::entity>(id - 1)) : Entity();
	if (request.material.isValid()) {
		// Bırakılan materyal tıklanan nesnenin bütün materyal yuvalarına.
		MeshRenderer* renderer = entity ? entity.getComponent<MeshRenderer>() : nullptr;
		if (!renderer)
			return;
		const ComponentRef ref{ "MeshRenderer" };
		const std::string before = captureComponent(entity, ref);
		if (renderer->materials.empty())
			renderer->materials.push_back(Material(request.material));
		for (Material& material : renderer->materials)
			material = Material(request.material);
		const std::string after = captureComponent(entity, ref);
		if (context.isEditing())
			context.execute(std::make_unique<ComponentDataCommand>("Materyal ata", entity.getID(), ref, before, after));
		return;
	}
	if (!entity) {
		if (!request.additive)
			context.selection.clear();
		return;
	}
	if (request.additive)
		context.selection.toggle(entity.getID());
	else
		context.selection.select(entity.getID());
}

void SceneViewPanel::handleClicks(EditorContext& /*context*/, const ImVec2& imageMin) {
	// Bırakılınca (sürüklenmediyse) seçilir: kamera hareketi (Alt + sol tık) ve gizmo sürüklemesi seçim değildir.
	const ImGuiIO& io = ImGui::GetIO();
	if (m_iconClicked) {
		m_iconClicked = false;
		return;
	}
	if (m_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()) {
		m_clickStarted = true;
		m_clickPosition = io.MousePos;
	}
	if (m_clickStarted && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
		m_clickStarted = false;
		const float dx = io.MousePos.x - m_clickPosition.x, dy = io.MousePos.y - m_clickPosition.y;
		if (dx * dx + dy * dy < 16.0f && !m_pick) {
			PickRequest request;
			request.x = static_cast<uint32_t>(std::max(0.0f, io.MousePos.x - imageMin.x));
			request.y = static_cast<uint32_t>(std::max(0.0f, io.MousePos.y - imageMin.y));
			request.additive = io.KeyCtrl;
			m_pick = request;
		}
	}
}

void SceneViewPanel::drawGizmo(EditorContext& context, const ImVec2& imageMin) {
	const std::vector<Entity> selected = context.getSelectedEntities();
	const Entity primary = context.getPrimarySelection();
	ImGuizmo::SetOrthographic(false);
	ImGuizmo::SetDrawlist();
	ImGuizmo::SetRect(imageMin.x, imageMin.y, m_size.x, m_size.y);
	ImGuizmo::Enable(!m_camera.isControlling());
	if (!primary || context.gizmoMode == GizmoMode::None || !context.colliderEdit.empty()) {
		m_gizmoActive = false;	// collider düzenlenirken taşıma gizmo'su yerine tutamaçlar
		return;
	}

	// Gizmo'nun matrisi: tek seçimde nesnenin dünyadaki matrisi; çoklu seçimde ortalama konumda (eksenler birincilinki).
	glm::mat4 gizmo = toGlm(primary.getTransform().getWorldMatrix());
	if (selected.size() > 1) {
		glm::vec3 center(0.0f);
		for (const Entity entity : selected)
			center += toGlm(entity.getTransform().getWorldPosition());
		center /= static_cast<float>(selected.size());
		gizmo[3] = glm::vec4(center, 1.0f);
	}
	const glm::mat4 before = gizmo;
	const glm::mat4 view = getViewMatrix(), projection = getProjectionMatrix();
	ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
	float snapValue = context.snapTranslate;
	if (context.gizmoMode == GizmoMode::Rotate) {
		operation = ImGuizmo::ROTATE;
		snapValue = context.snapRotate;
	}
	else if (context.gizmoMode == GizmoMode::Scale) {
		operation = ImGuizmo::SCALE;
		snapValue = context.snapScale;
	}
	const bool snap = context.snap || ImGui::GetIO().KeyCtrl;
	const float snapValues[3] = { snapValue, snapValue, snapValue };
	// Ölçek her zaman yerel eksenlerde (dünya ekseninde ölçek eğri bir matris üretir).
	const ImGuizmo::MODE mode = context.gizmoLocal || operation == ImGuizmo::SCALE ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
	ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation, mode, glm::value_ptr(gizmo), nullptr, snap ? snapValues : nullptr);

	const bool using_ = ImGuizmo::IsUsing();
	if (using_ && !m_gizmoActive) {
		// Sürükleme başladı: undo için başlangıç değerleri.
		m_gizmoActive = true;
		m_gizmoBefore.clear();
		for (const Entity entity : selected)
			m_gizmoBefore.push_back({ entity.getID(), captureComponent(entity, { "Transform" }), {} });
	}
	if (using_ && gizmo != before) {
		// Bu frame'in değişimi dünyada: yeni = delta * eski. Her nesnenin dünya matrisine uygulanır, sonra parent'ına göre
		// yerel değerlere ayrıştırılır.
		const glm::mat4 delta = gizmo * glm::inverse(before);
		for (const Entity entity : selected) {
			Transform& transform = entity.getTransform();
			const glm::mat4 world = selected.size() == 1 ? gizmo : delta * toGlm(transform.getWorldMatrix());
			const Entity parent = entity.getParent();
			const glm::mat4 local = parent ? glm::inverse(toGlm(parent.getTransform().getWorldMatrix())) * world : world;
			glm::vec3 scale, translation, skew;
			glm::vec4 perspective;
			glm::quat rotation;
			if (!glm::decompose(local, scale, rotation, translation, skew, perspective))
				continue;
			transform.position = fromGlm(translation);
			if (operation == ImGuizmo::ROTATE || selected.size() > 1)
				transform.rotation = fromGlm(glm::normalize(rotation));
			if (operation == ImGuizmo::SCALE)
				transform.scale = fromGlm(scale);
		}
	}
	if (!using_ && m_gizmoActive) {
		// Sürükleme bitti: tek bir undo adımı.
		m_gizmoActive = false;
		std::vector<TransformsCommand::Change> changes;
		for (TransformsCommand::Change& change : m_gizmoBefore) {
			if (const Entity entity = context.getActiveScene().findByID(change.entity)) {
				change.after = captureComponent(entity, { "Transform" });
				if (change.after != change.before)
					changes.push_back(change);
			}
		}
		if (!changes.empty() && context.isEditing())
			context.execute(std::make_unique<TransformsCommand>(std::move(changes)));
	}
}

void SceneViewPanel::handleDrop(EditorContext& context, const ImVec2& imageMin) {
	if (!ImGui::BeginDragDropTarget())
		return;
	const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(Gui::AssetPayload);
	if (payload && payload->DataSize >= static_cast<int>(sizeof(uint64_t))) {
		uint64_t raw = 0;
		std::memcpy(&raw, payload->Data, sizeof(raw));
		dropAsset(context, UUID(raw), ImVec2(ImGui::GetMousePos().x - imageMin.x, ImGui::GetMousePos().y - imageMin.y));
	}
	ImGui::EndDragDropTarget();
}

Entity SceneViewPanel::dropAsset(EditorContext& context, UUID asset, const ImVec2& pixel) {
	Entity created;
	const AssetMetadata* metadata = context.assets ? context.assets->getMetadata(asset) : nullptr;
	{
		if (metadata && context.isEditing()) {
			switch (metadata->type) {
			case AssetType::Texture:
				// Arayüz görünümünde: bırakılan yerde resim öğesi.
				if (m_uiMode)
					created = Actions::createUIImage(context, metadata->id, fromGlm(uiViewToScreen(glm::vec2(pixel.x, pixel.y))));
				break;
			case AssetType::Model:
				if (const Entity root = instantiateModel(*context.assets, *context.editScene, metadata->id)) {
					root.getTransform().position = groundPoint(pixel);
					context.execute(EntityPresenceCommand::created("Model ekle: " + metadata->name, { root }));
					created = root;
				}
				break;
			case AssetType::Mesh: {
				const Entity entity = context.editScene->createEntity(metadata->name);
				entity.addComponent<MeshRenderer>().mesh = Mesh(metadata->id);
				entity.getTransform().position = groundPoint(pixel);
				context.execute(EntityPresenceCommand::created("Mesh ekle: " + metadata->name, { entity }));
				created = entity;
				break;
			}
			case AssetType::Material:
				if (!m_pick) {
					PickRequest request;
					request.x = static_cast<uint32_t>(std::max(0.0f, pixel.x));
					request.y = static_cast<uint32_t>(std::max(0.0f, pixel.y));
					request.material = metadata->id;
					m_pick = request;
				}
				break;
			case AssetType::Scene:
				context.requestedScene = metadata->id;
				break;
			case AssetType::Prefab: {
				const Vector3 position = groundPoint(pixel);
				created = Actions::instantiatePrefab(context, metadata->id, {}, &position);
				break;
			}
			case AssetType::AudioClip: {
				// Unity'deki gibi: sesi çalan bir nesne.
				created = Actions::createAudioSource(context, metadata->id);
				if (created)
					created.getTransform().position = groundPoint(pixel);
				break;
			}
			default:
				break;
			}
		}
	}
	return created;
}

void SceneViewPanel::drawToolbar(EditorContext& context) {
	if (Gui::toggleButton(ICON_FA_DISPLAY "  2D", m_uiMode, "Arayüz görünümü: ekran canvas'larını oyun görüntüsünün boyutunda düzenle\n"
		"(tıkla: seç, sürükle: taşı, tutamaçlar: boyutlandır, tekerlek: yakınlaştır, sağ / orta tuş: kaydır, F: sığdır)"))
		setUIMode(!m_uiMode);
	ImGui::SameLine();
	if (m_uiMode) {
		if (ImGui::Button(ICON_FA_EXPAND "  Sığdır"))
			m_uiFitPending = true;
		ImGui::SameLine();
		ImGui::TextDisabled("%%%.0f", m_uiZoom * 100.0f);
		return;
	}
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
	if (Gui::toggleButton(ICON_FA_LIGHTBULB, m_showIcons, "Işık, kamera ve ses kaynağı ikonları"))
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
	for (const Entity entity : context.getActiveScene().findEntitiesWith<AudioSource>()) {
		if (!entity.hasComponent<Light>() && !entity.hasComponent<Camera>())
			drawIcon(entity, ICON_FA_VOLUME_HIGH, IM_COL32(120, 190, 255, 255));
	}
	if (clicked) {
		m_iconClicked = true;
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
	// Seçim bir arayüz öğesine geçince arayüz görünümü, başka bir nesneye geçince 3D görünüm.
	if (const Entity primary = context.getPrimarySelection(); primary && primary.getID() != m_lastSelection) {
		m_lastSelection = primary.getID();
		setUIMode(isScreenUIElement(primary));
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
	handleDrop(context, imageMin);
	if (m_uiMode) {
		drawUIMode(context, imageMin);
	}
	else {
		drawOverlay(context, imageMin, m_size);
		drawGizmo(context, imageMin);
		drawColliderHandles(context, imageMin);
		handleClicks(context, imageMin);
	}

	// Bilgi: sağ altta kamera hızı / kontroller
	const std::string info = context.playState == PlayState::Simulate ? std::string(ICON_FA_FLASK "  Simulate: yalnızca fizik")
		: context.isPlaying() ? std::string(ICON_FA_PLAY "  Oynatılıyor") : std::string();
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
	// Oyun arayüzü (ekran canvas'ları) görüntünün üstüne.
	context.renderer->renderUI(commandList, context.getActiveScene(), m_display.getColor(), glm::vec2(static_cast<float>(width), static_cast<float>(height)));
}

bool GameViewPanel::isReceivingInput(const EditorContext& context) const {
	return m_focused && context.playState == PlayState::Play;
}

void GameViewPanel::onImGuiRender(EditorContext& context) {
	m_visible = false;
	// Oyunun girdisi (Input::, action'lar) yalnızca Play'de ve bu görünüm odaktayken (Unity'deki gibi): Inspector'da yazılan
	// tuşlar oyuna gitmez. Fare konumu görüntünün sol üst köşesine göre. Bir sonraki frame'in script'leri bunu görür.
	GameInput::setRouting(false);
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
	const bool muted = AudioEngine::isMuted();
	if (Gui::toggleButton(muted ? ICON_FA_VOLUME_XMARK : ICON_FA_VOLUME_HIGH, muted, muted ? "Oyunun sesi kapalı (açmak için tıklayın)" : "Oyunun sesini kapat"))
		AudioEngine::setMuted(!muted);
	ImGui::SameLine();
	ImGui::TextDisabled("%s", context.playState == PlayState::Simulate ? ICON_FA_FLASK "  Simulate: yalnızca fizik, script'ler çalışmıyor"
		: context.isPlaying() ? ICON_FA_PLAY "  oyun çalışıyor" : "oyun duruyor: Play ile başlar");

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
	// Oyunun ekran boyutu (Screen::getSize, arayüzün ölçeği) bu görünümün boyutudur.
	GameInput::setScreenSize(glm::vec2(std::floor(size.x), std::floor(size.y)));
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
	const ImVec2 origin = ImGui::GetItemRectMin();
	m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	GameInput::setRouting(context.playState == PlayState::Play && m_focused, glm::vec2(origin.x, origin.y));
	if (context.playState == PlayState::Play && !m_focused) {
		// Odakta değilken oyunun tuş almadığı belli olsun.
		const char* hint = ICON_FA_KEYBOARD "  Girdi için Oyun görünümüne tıklayın";
		const ImVec2 hintSize = ImGui::CalcTextSize(hint);
		const ImVec2 position(origin.x + (size.x - hintSize.x) * 0.5f, origin.y + 8.0f);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(ImVec2(position.x - 8.0f, position.y - 4.0f), ImVec2(position.x + hintSize.x + 8.0f, position.y + hintSize.y + 4.0f),
			ImGui::GetColorU32(ImGuiCol_PopupBg, 0.85f), 4.0f);
		draw->AddText(position, ImGui::GetColorU32(ImGuiCol_Text), hint);
	}
	ImGui::End();
}
