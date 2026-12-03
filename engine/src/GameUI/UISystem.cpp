#include "GameUI/UISystem.h"
#include "Catalyst/Input.h"
#include "Catalyst/Scene/Camera.h"
#include "Catalyst/Scene/UI.h"
#include "Core/Input/GameInput.h"
#include "Core/Profiler.h"
#include "Math/MathInterop.h"
#include "Renderer/RenderView.h"
#include "Scene/SceneHost.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

using namespace Catalyst;

namespace {
	glm::mat3 translation(glm::vec2 offset) {
		glm::mat3 matrix(1.0f);
		matrix[2] = glm::vec3(offset, 1.0f);
		return matrix;
	}

	glm::mat3 scaling(glm::vec2 scale) {
		glm::mat3 matrix(1.0f);
		matrix[0][0] = scale.x;
		matrix[1][1] = scale.y;
		return matrix;
	}

	// +Y aşağı uzayda pozitif açı saat yönünde döndürür.
	glm::mat3 rotation(float degrees) {
		const float radians = glm::radians(degrees);
		const float c = std::cos(radians), s = std::sin(radians);
		glm::mat3 matrix(1.0f);
		matrix[0] = glm::vec3(c, s, 0.0f);
		matrix[1] = glm::vec3(-s, c, 0.0f);
		return matrix;
	}

	bool isActiveSelf(const entt::registry& registry, entt::entity entity) {
		const NameComponent* name = registry.try_get<NameComponent>(entity);
		return !name || name->active;
	}

	template<typename Function>
	void forEachChild(const entt::registry& registry, entt::entity parent, Function&& function) {
		const RelationshipComponent* relationship = registry.try_get<RelationshipComponent>(parent);
		for (entt::entity child = relationship ? relationship->firstChild : entt::null; child != entt::null;) {
			const entt::entity next = registry.get<RelationshipComponent>(child).nextSibling;
			function(child);
			child = next;
		}
	}

	// Öğenin dikdörtgeni parent'ın yerel uzayında: parent yerel -> öğe yerel dönüşümün tersi (öğe yerel -> parent).
	glm::mat3 computeElementMatrix(const RectTransform& rect, glm::vec2 parentSize, glm::vec2& outSize) {
		const glm::vec2 anchorMin = toGlm(rect.anchorMin), anchorMax = toGlm(rect.anchorMax), pivot = toGlm(rect.pivot);
		const glm::vec2 minPoint = parentSize * anchorMin, maxPoint = parentSize * anchorMax;
		const glm::vec2 span = maxPoint - minPoint;
		outSize = glm::max(span + toGlm(rect.size), glm::vec2(0.0f));
		const glm::vec2 pivotPosition = minPoint + span * pivot + toGlm(rect.position);
		return translation(pivotPosition) * rotation(rect.rotation) * scaling(toGlm(rect.scale)) * translation(-pivot * outSize);
	}

	void layoutChildren(Scene& scene, const entt::registry& registry, entt::entity parent, const glm::mat3& parentToCanvas, glm::vec2 parentSize,
		uint32_t depth, uint32_t canvasIndex, UILayout& out) {
		forEachChild(registry, parent, [&](entt::entity child) {
			if (!isActiveSelf(registry, child))
				return;
			if (const RectTransform* rect = registry.try_get<RectTransform>(child)) {
				UIElementLayout element;
				element.entity = SceneHost::makeEntity(scene, child);
				element.canvas = canvasIndex;
				element.depth = depth;
				element.toCanvas = parentToCanvas * computeElementMatrix(*rect, parentSize, element.size);
				out.elements.push_back(element);
				const glm::mat3 toCanvas = element.toCanvas;
				const glm::vec2 size = element.size;
				layoutChildren(scene, registry, child, toCanvas, size, depth + 1, canvasIndex, out);
			}
			else {
				// RectTransform'u olmayan ara nesne: çocukları onun parent'ına göre yerleşir.
				layoutChildren(scene, registry, child, parentToCanvas, parentSize, depth + 1, canvasIndex, out);
			}
		});
	}

	bool isHitTarget(Entity entity, UISystem::PickMode mode) {
		if (entity.hasComponent<UIButton>())
			return true;
		const UIImage* image = entity.getComponent<UIImage>();
		const UIText* text = entity.getComponent<UIText>();
		if (mode == UISystem::PickMode::AnyGraphic)
			return image || text;
		return (image && image->raycastTarget) || (text && text->raycastTarget);
	}

	bool insideElement(const UIElementLayout& element, glm::vec2 canvasPoint) {
		if (std::abs(glm::determinant(element.toCanvas)) < 1.0e-12f)
			return false;
		const glm::vec2 local = UISystem::transformPoint(glm::inverse(element.toCanvas), canvasPoint);
		return local.x >= 0.0f && local.y >= 0.0f && local.x <= element.size.x && local.y <= element.size.y;
	}

	Entity hitCanvas(const UILayout& layout, const UICanvasLayout& canvas, glm::vec2 canvasPoint, UISystem::PickMode mode) {
		for (uint32_t i = canvas.firstElement + canvas.elementCount; i-- > canvas.firstElement;) {
			const UIElementLayout& element = layout.elements[i];
			if (isHitTarget(element.entity, mode) && insideElement(element, canvasPoint))
				return element.entity;
		}
		return {};
	}

	glm::vec2 screenCenter(const UILayout& layout, const UIElementLayout& element) {
		return UISystem::transformPoint(layout.canvases[element.canvas].toScreen * element.toCanvas, element.size * 0.5f);
	}

	// Tıklanan öğenin (ya da bir üstünün) butonu: buton içindeki resim ve yazılar da butona tıklar.
	entt::entity buttonOf(const entt::registry& registry, entt::entity entity) {
		for (entt::entity current = entity; current != entt::null;) {
			if (registry.all_of<UIButton>(current))
				return current;
			if (registry.all_of<Canvas>(current))
				break;
			const RelationshipComponent* relationship = registry.try_get<RelationshipComponent>(current);
			current = relationship ? relationship->parent : entt::null;
		}
		return entt::null;
	}

	// Klavye / gamepad ile gezilebilen butonlar: ekran canvas'larında, etkileşime açık.
	struct NavigationTarget {
		entt::entity entity;
		glm::vec2 center;
	};

	entt::entity navigate(const std::vector<NavigationTarget>& targets, entt::entity from, glm::vec2 direction) {
		const auto current = std::find_if(targets.begin(), targets.end(), [&](const NavigationTarget& target) { return target.entity == from; });
		if (current == targets.end()) {
			// Seçili yok: en üstteki (aynı yükseklikte en soldaki).
			const auto first = std::min_element(targets.begin(), targets.end(), [](const NavigationTarget& a, const NavigationTarget& b) {
				return std::make_tuple(std::round(a.center.y / 4.0f), a.center.x) < std::make_tuple(std::round(b.center.y / 4.0f), b.center.x);
			});
			return first != targets.end() ? first->entity : entt::null;
		}
		entt::entity best = entt::null;
		float bestScore = std::numeric_limits<float>::max();
		for (const NavigationTarget& target : targets) {
			if (target.entity == from)
				continue;
			const glm::vec2 offset = target.center - current->center;
			const float along = glm::dot(offset, direction);
			if (along <= 1.0f)
				continue;
			const float across = std::abs(offset.x * direction.y - offset.y * direction.x);
			const float score = along + across * 2.0f;
			if (score < bestScore) {
				bestScore = score;
				best = target.entity;
			}
		}
		return best != entt::null ? best : from;
	}
}

const UIElementLayout* UILayout::find(Entity entity) const {
	for (const UIElementLayout& element : elements)
		if (element.entity == entity)
			return &element;
	return nullptr;
}

float UISystem::computeCanvasScale(const Canvas& canvas, glm::vec2 screenSize) {
	if (canvas.scaleMode == CanvasScaleMode::ConstantPixelSize)
		return std::max(canvas.scaleFactor, 0.01f);
	if (screenSize.x < 1.0f || screenSize.y < 1.0f)
		return 1.0f;
	const float referenceWidth = std::max(canvas.referenceResolution.x, 1.0f), referenceHeight = std::max(canvas.referenceResolution.y, 1.0f);
	// Logaritmik karışım: genişliğe ve yüksekliğe uyumun ortası, ekran oranı değişse de dengeli kalır.
	const float widthLog = std::log2(screenSize.x / referenceWidth), heightLog = std::log2(screenSize.y / referenceHeight);
	const float match = std::clamp(canvas.matchWidthOrHeight, 0.0f, 1.0f);
	return std::max(std::exp2(widthLog + (heightLog - widthLog) * match), 0.01f);
}

void UISystem::computeLayout(Scene& scene, glm::vec2 screenSize, UILayout& out) {
	CATALYST_PROFILE_FUNCTION();
	out.screenSize = screenSize;
	out.canvases.clear();
	out.elements.clear();
	const SceneData& data = SceneHost::getData(scene);
	const entt::registry& registry = data.registry;
	if (registry.view<Canvas>().empty())
		return;

	// Kök canvas'lar hiyerarşi sırasıyla: üstünde Canvas olan canvas, üstündekinin bir öğesidir.
	std::vector<entt::entity> roots;
	std::vector<entt::entity> stack;
	for (entt::entity root = data.firstRoot; root != entt::null; root = registry.get<RelationshipComponent>(root).nextSibling)
		stack.push_back(root);
	std::reverse(stack.begin(), stack.end());
	while (!stack.empty()) {
		const entt::entity entity = stack.back();
		stack.pop_back();
		if (!isActiveSelf(registry, entity))
			continue;
		if (registry.all_of<Canvas>(entity)) {
			roots.push_back(entity);
			continue;
		}
		const size_t first = stack.size();
		forEachChild(registry, entity, [&](entt::entity child) { stack.push_back(child); });
		std::reverse(stack.begin() + static_cast<std::ptrdiff_t>(first), stack.end());
	}
	std::stable_sort(roots.begin(), roots.end(), [&](entt::entity a, entt::entity b) {
		return registry.get<Canvas>(a).sortOrder < registry.get<Canvas>(b).sortOrder;
	});

	for (const entt::entity root : roots) {
		const Canvas& canvas = registry.get<Canvas>(root);
		UICanvasLayout layout;
		layout.entity = SceneHost::makeEntity(scene, root);
		layout.worldSpace = canvas.renderMode == CanvasRenderMode::WorldSpace;
		layout.sortOrder = canvas.sortOrder;
		if (!layout.worldSpace) {
			layout.scale = computeCanvasScale(canvas, screenSize);
			layout.size = glm::max(screenSize, glm::vec2(1.0f)) / layout.scale;
			layout.toScreen = scaling(glm::vec2(layout.scale));
		}
		else {
			// Dünyada: boyutu ve dayanak noktası canvas'ın RectTransform'unda; +Y yukarı, bir birim pixelsPerUnit UI pikseli.
			const RectTransform* rect = registry.try_get<RectTransform>(root);
			layout.size = rect ? glm::max(toGlm(rect->size), glm::vec2(1.0f)) : glm::vec2(100.0f);
			const glm::vec2 pivot = rect ? toGlm(rect->pivot) : glm::vec2(0.5f);
			const float unit = 1.0f / std::max(canvas.pixelsPerUnit, 0.0001f);
			glm::mat4 local(1.0f);
			local[0][0] = unit;
			local[1][1] = -unit;
			local[3] = glm::vec4(-pivot.x * layout.size.x * unit, pivot.y * layout.size.y * unit, 0.0f, 1.0f);
			layout.toWorld = computeWorldMatrix(registry, root) * local;
		}
		const uint32_t canvasIndex = static_cast<uint32_t>(out.canvases.size());
		layout.firstElement = static_cast<uint32_t>(out.elements.size());
		// Canvas'ın kendisi de bir öğedir (üstündeki UIImage tüm canvas'ı kaplar).
		UIElementLayout self;
		self.entity = layout.entity;
		self.canvas = canvasIndex;
		self.size = layout.size;
		out.elements.push_back(self);
		layoutChildren(scene, registry, root, glm::mat3(1.0f), layout.size, 1, canvasIndex, out);
		layout.elementCount = static_cast<uint32_t>(out.elements.size()) - layout.firstElement;
		out.canvases.push_back(layout);
	}
}

Entity UISystem::hitTest(const UILayout& layout, glm::vec2 screenPoint, PickMode mode, const glm::mat4* viewProjection) {
	// Ekran canvas'ları: üstteki (sortOrder'ı büyük olan) önce, her canvas'ta sondan başa (üstte çizilen önce).
	for (size_t i = layout.canvases.size(); i-- > 0;) {
		const UICanvasLayout& canvas = layout.canvases[i];
		if (canvas.worldSpace)
			continue;
		const glm::vec2 canvasPoint = transformPoint(glm::inverse(canvas.toScreen), screenPoint);
		if (const Entity hit = hitCanvas(layout, canvas, canvasPoint, mode))
			return hit;
	}
	if (!viewProjection || layout.screenSize.x < 1.0f || layout.screenSize.y < 1.0f)
		return {};
	// Dünya canvas'ları: kameradan geçen ışının canvas düzlemini kestiği nokta; en yakın canvas.
	const glm::mat4 inverse = glm::inverse(*viewProjection);
	const glm::vec2 ndc(screenPoint.x / layout.screenSize.x * 2.0f - 1.0f, 1.0f - screenPoint.y / layout.screenSize.y * 2.0f);
	glm::vec4 nearPoint = inverse * glm::vec4(ndc, 0.0f, 1.0f), farPoint = inverse * glm::vec4(ndc, 1.0f, 1.0f);
	if (std::abs(nearPoint.w) < 1.0e-8f || std::abs(farPoint.w) < 1.0e-8f)
		return {};
	nearPoint /= nearPoint.w;
	farPoint /= farPoint.w;
	Entity best;
	float bestDistance = std::numeric_limits<float>::max();
	for (const UICanvasLayout& canvas : layout.canvases) {
		if (!canvas.worldSpace || std::abs(glm::determinant(canvas.toWorld)) < 1.0e-12f)
			continue;
		const glm::mat4 toCanvas = glm::inverse(canvas.toWorld);
		const glm::vec3 origin = glm::vec3(toCanvas * nearPoint);
		const glm::vec3 direction = glm::vec3(toCanvas * farPoint) - origin;
		if (std::abs(direction.z) < 1.0e-8f)
			continue;
		const float t = -origin.z / direction.z;
		if (t < 0.0f || t > 1.0f || t >= bestDistance)
			continue;
		const glm::vec3 point = origin + direction * t;
		if (const Entity hit = hitCanvas(layout, canvas, glm::vec2(point), mode)) {
			best = hit;
			bestDistance = t;
		}
	}
	return best;
}

std::optional<std::array<glm::vec2, 4>> UISystem::getScreenCorners(const UILayout& layout, const UIElementLayout& element) {
	const UICanvasLayout& canvas = layout.canvases[element.canvas];
	if (canvas.worldSpace)
		return std::nullopt;
	const glm::mat3 matrix = canvas.toScreen * element.toCanvas;
	return std::array<glm::vec2, 4>{ transformPoint(matrix, { 0.0f, 0.0f }), transformPoint(matrix, { element.size.x, 0.0f }),
		transformPoint(matrix, element.size), transformPoint(matrix, { 0.0f, element.size.y }) };
}

void UISystem::update(Scene& scene, glm::vec2 screenSize) {
	CATALYST_PROFILE_FUNCTION();
	SceneData& data = SceneHost::getData(scene);
	entt::registry& registry = data.registry;
	if (registry.view<Canvas>().empty() && registry.view<UIButton>().empty())
		return;
	UILayout layout;
	computeLayout(scene, screenSize, layout);

	// Yerleşim bileşenlere: script'ler RectTransform'dan ekrandaki yeri ve boyutu okuyabilsin.
	for (auto [entity, rect] : registry.view<RectTransform>().each())
		rect.m_state.valid = false;
	for (const UICanvasLayout& canvas : layout.canvases)
		registry.get<Canvas>(SceneHost::getHandle(canvas.entity)).m_scale = canvas.worldSpace ? 1.0f : canvas.scale;
	for (const UIElementLayout& element : layout.elements) {
		RectTransform* rect = registry.try_get<RectTransform>(SceneHost::getHandle(element.entity));
		if (!rect)
			continue;
		const UICanvasLayout& canvas = layout.canvases[element.canvas];
		const glm::mat3 matrix = canvas.toScreen * element.toCanvas;
		rect->m_state.matrix[0] = matrix[0][0];
		rect->m_state.matrix[1] = matrix[0][1];
		rect->m_state.matrix[2] = matrix[1][0];
		rect->m_state.matrix[3] = matrix[1][1];
		rect->m_state.matrix[4] = matrix[2][0];
		rect->m_state.matrix[5] = matrix[2][1];
		rect->m_state.width = element.size.x;
		rect->m_state.height = element.size.y;
		rect->m_state.valid = !canvas.worldSpace;
	}

	// Fare: altındaki en üstteki öğenin butonu. Dünya canvas'ları oyunu çizen kameranın ışınıyla.
	const bool inputEnabled = GameInput::isEnabled();
	std::optional<glm::mat4> viewProjection;
	if (const Entity camera = SceneHost::findMainCamera(scene); camera && screenSize.x >= 1.0f && screenSize.y >= 1.0f) {
		const Camera* settings = camera.getComponent<Camera>();
		const Transform& transform = camera.getTransform();
		viewProjection = toGlm(settings->getProjectionMatrix(screenSize.x / screenSize.y))
			* makeViewMatrix(toGlm(transform.getWorldPosition()), toGlm(transform.getWorldRotation()));
	}
	const glm::vec2 mouse = toGlm(Input::getMousePosition());
	const Entity hit = inputEnabled ? hitTest(layout, mouse, PickMode::Raycast, viewProjection ? &*viewProjection : nullptr) : Entity();
	entt::entity hovered = hit ? buttonOf(registry, SceneHost::getHandle(hit)) : entt::null;
	if (hovered != entt::null && !registry.get<UIButton>(hovered).interactable)
		hovered = entt::null;

	// Gezilebilen butonlar (ekranda, etkileşime açık).
	std::vector<NavigationTarget> targets;
	for (const UIElementLayout& element : layout.elements) {
		const entt::entity handle = SceneHost::getHandle(element.entity);
		const UIButton* button = registry.try_get<UIButton>(handle);
		if (button && button->interactable && !layout.canvases[element.canvas].worldSpace)
			targets.push_back({ handle, screenCenter(layout, element) });
	}
	const auto isTarget = [&](entt::entity entity) {
		return std::any_of(targets.begin(), targets.end(), [&](const NavigationTarget& target) { return target.entity == entity; });
	};
	const auto isUsable = [&](entt::entity entity) {
		if (entity == entt::null || !registry.valid(entity) || !registry.all_of<UIButton>(entity) || !registry.get<UIButton>(entity).interactable)
			return false;
		return layout.find(SceneHost::makeEntity(scene, entity)) != nullptr;
	};

	UIInputState& state = data.ui;
	if (!isUsable(state.pressed))
		state.pressed = entt::null;
	if (!isUsable(state.keyPressed))
		state.keyPressed = entt::null;
	if (!isTarget(state.selected))
		state.selected = entt::null;

	entt::entity clicked = entt::null;
	// Fare: basılınca üstündeki buton basılı, bırakılınca hâlâ üstündeyse tıklanmış.
	if (hovered != entt::null)
		state.selected = entt::null;	// fare kullanılınca klavye seçimi bırakılır
	if (Input::isMouseButtonDown(Mouse::ButtonLeft))
		state.pressed = hovered;
	if (Input::isMouseButtonUp(Mouse::ButtonLeft)) {
		if (state.pressed != entt::null && state.pressed == hovered)
			clicked = state.pressed;
		state.pressed = entt::null;
	}

	// Klavye ve gamepad: ok tuşları / D-pad / sol çubuk gezer; Enter / Boşluk / A tıklar.
	glm::vec2 direction(0.0f);
	if (Input::isKeyDown(Key::Up) || Input::isGamepadButtonDown(GamepadButton::DPadUp))
		direction = { 0.0f, -1.0f };
	else if (Input::isKeyDown(Key::Down) || Input::isGamepadButtonDown(GamepadButton::DPadDown))
		direction = { 0.0f, 1.0f };
	else if (Input::isKeyDown(Key::Left) || Input::isGamepadButtonDown(GamepadButton::DPadLeft))
		direction = { -1.0f, 0.0f };
	else if (Input::isKeyDown(Key::Right) || Input::isGamepadButtonDown(GamepadButton::DPadRight))
		direction = { 1.0f, 0.0f };
	const glm::vec2 stick(Input::getGamepadAxis(GamepadAxis::LeftX), -Input::getGamepadAxis(GamepadAxis::LeftY));	// çubukta +Y yukarı
	if (glm::length(stick) < 0.3f) {
		state.stickNeutral = true;
	}
	else if (state.stickNeutral && glm::length(stick) > 0.6f) {
		state.stickNeutral = false;
		if (direction == glm::vec2(0.0f))
			direction = std::abs(stick.x) > std::abs(stick.y) ? glm::vec2(stick.x > 0.0f ? 1.0f : -1.0f, 0.0f) : glm::vec2(0.0f, stick.y > 0.0f ? 1.0f : -1.0f);
	}
	if (direction != glm::vec2(0.0f) && !targets.empty())
		state.selected = navigate(targets, state.selected, direction);
	const bool submitDown = Input::isKeyDown(Key::Enter) || Input::isKeyDown(Key::KPEnter) || Input::isKeyDown(Key::Space)
		|| Input::isGamepadButtonDown(GamepadButton::A);
	const bool submitUp = Input::isKeyUp(Key::Enter) || Input::isKeyUp(Key::KPEnter) || Input::isKeyUp(Key::Space)
		|| Input::isGamepadButtonUp(GamepadButton::A);
	if (submitDown && state.selected != entt::null)
		state.keyPressed = state.selected;
	if (submitUp) {
		if (state.keyPressed != entt::null && state.keyPressed == state.selected)
			clicked = state.keyPressed;
		state.keyPressed = entt::null;
	}

	for (auto [entity, button] : registry.view<UIButton>().each()) {
		const bool usable = button.interactable;
		button.m_state.hovered = usable && entity == hovered;
		button.m_state.selected = usable && entity == state.selected;
		button.m_state.pressed = usable && ((entity == state.pressed && entity == hovered) || entity == state.keyPressed);
		button.m_state.clicked = usable && entity == clicked;
	}
}

// --- Bileşenlerin motor tarafı (Catalyst/Scene/UI.h) ---

Vector2 RectTransform::getRectSize() const {
	return { m_state.width, m_state.height };
}

bool RectTransform::containsScreenPoint(const Vector2& point) const {
	if (!m_state.valid)
		return false;
	glm::mat3 matrix(1.0f);
	matrix[0] = glm::vec3(m_state.matrix[0], m_state.matrix[1], 0.0f);
	matrix[1] = glm::vec3(m_state.matrix[2], m_state.matrix[3], 0.0f);
	matrix[2] = glm::vec3(m_state.matrix[4], m_state.matrix[5], 1.0f);
	if (std::abs(glm::determinant(matrix)) < 1.0e-12f)
		return false;
	const glm::vec2 local = UISystem::transformPoint(glm::inverse(matrix), toGlm(point));
	return local.x >= 0.0f && local.y >= 0.0f && local.x <= m_state.width && local.y <= m_state.height;
}

Vector2 RectTransform::getScreenCenter() const {
	const float x = m_state.width * 0.5f, y = m_state.height * 0.5f;
	return { m_state.matrix[0] * x + m_state.matrix[2] * y + m_state.matrix[4], m_state.matrix[1] * x + m_state.matrix[3] * y + m_state.matrix[5] };
}

Color UIButton::getCurrentColor() const {
	if (!interactable)
		return disabledColor;
	if (m_state.pressed)
		return pressedColor;
	if (m_state.hovered || m_state.selected)
		return hoverColor;
	return normalColor;
}
