#include "Inspector/FieldDrawer.h"
#include "UI/EditorUI.h"

#include <imgui/imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <format>

using namespace Catalyst;
using namespace Catalyst::Editor;

// Inspector'daki AnimationCurve alanı: hücrede küçük önizleme, tıklayınca eğri düzenleyicisi (açılır pencere).
//   - üstte hazır eğriler ve uçlardaki davranış (wrapMode)
//   - ızgarada anahtarlar: sürükle (Ctrl: adımlı), çift tık: ekle, sağ tık: mod / sil, Delete: sil
//   - seçili anahtarın eğim tutamaçları (sürükleyince Serbest olur) ve sayısal alanları
// Undo: sürükleme başlayınca "activated", bırakınca "committed" (Inspector tek komut oluşturur).

namespace {
	// Izgara etiketi: adıma yuvarlanmış değer; -0 yerine 0 (std::round(-0.01) "-0" yazardı).
	float gridLabel(float value, float step) {
		const float rounded = std::round(value / step) * step;
		return rounded == 0.0f ? 0.0f : rounded;
	}

	struct View {
		float t0 = 0.0f, t1 = 1.0f;		// zaman aralığı
		float v0 = 0.0f, v1 = 1.0f;		// değer aralığı
	};

	enum class Drag : uint8_t { None, Key, InHandle, OutHandle };

	// Aynı anda tek bir eğri düzenlenebilir (açılır pencere): durum burada.
	struct EditorState {
		int selected = -1;
		View view;
		bool fitPending = true;
		Drag drag = Drag::None;
		ImVec2 grabOffset;
	};
	EditorState s_state;

	constexpr float HandleLength = 45.0f;	// piksel
	constexpr const char* ModeNames[] = { "Yumuşak", "Doğrusal", "Sabit", "Serbest" };
	constexpr const char* WrapNames[] = { "Uçlarda kal", "Döngü", "Gidip gel" };

	ImVec2 operator+(const ImVec2& a, const ImVec2& b) { return { a.x + b.x, a.y + b.y }; }
	ImVec2 operator-(const ImVec2& a, const ImVec2& b) { return { a.x - b.x, a.y - b.y }; }
	float lengthSquared(const ImVec2& v) { return v.x * v.x + v.y * v.y; }

	// Eğrinin anahtar aralığını ve değerlerini saran görünüm (padding: kenar boşluğu oranı).
	View fit(const AnimationCurve& curve, float timePadding, float valuePadding) {
		if (curve.getKeyCount() == 0)
			return {};
		float t0 = curve.getStartTime(), t1 = curve.getEndTime();
		if (t1 - t0 < 1.0e-3f) {
			t0 -= 0.5f;
			t1 += 0.5f;
		}
		float v0 = FLT_MAX, v1 = -FLT_MAX;
		for (int i = 0; i <= 96; ++i) {
			const float value = curve.evaluate(t0 + (t1 - t0) * static_cast<float>(i) / 96.0f);
			v0 = std::min(v0, value);
			v1 = std::max(v1, value);
		}
		for (const Keyframe& key : curve.getKeys()) {
			v0 = std::min(v0, key.value);
			v1 = std::max(v1, key.value);
		}
		if (v1 - v0 < 1.0e-3f) {
			v0 -= 0.5f;
			v1 += 0.5f;
		}
		const float tp = (t1 - t0) * timePadding, vp = (v1 - v0) * valuePadding;
		return { t0 - tp, t1 + tp, v0 - vp, v1 + vp };
	}

	// Izgara aralığı: 1, 2, 5 x 10^n
	float niceStep(float range, float lines) {
		const float raw = std::max(range / lines, 1.0e-6f);
		const float magnitude = std::pow(10.0f, std::floor(std::log10(raw)));
		for (const float multiple : { 1.0f, 2.0f, 5.0f, 10.0f }) {
			if (multiple * magnitude >= raw)
				return multiple * magnitude;
		}
		return 10.0f * magnitude;
	}

	struct Mapping {
		ImVec2 min, max;
		View view;
		float scaleX() const { return (max.x - min.x) / (view.t1 - view.t0); }
		float scaleY() const { return (max.y - min.y) / (view.v1 - view.v0); }
		ImVec2 toScreen(float time, float value) const {
			return { min.x + (time - view.t0) * scaleX(), max.y - (value - view.v0) * scaleY() };
		}
		void toCurve(const ImVec2& point, float& time, float& value) const {
			time = view.t0 + (point.x - min.x) / scaleX();
			value = view.v0 + (max.y - point.y) / scaleY();
		}
	};

	void drawCurve(ImDrawList* draw, const AnimationCurve& curve, const Mapping& map, float from, float to, ImU32 color, float thickness) {
		if (to <= from)
			return;
		const int samples = std::clamp(static_cast<int>((map.toScreen(to, 0.0f).x - map.toScreen(from, 0.0f).x) / 2.0f), 2, 600);
		ImVector<ImVec2> points;
		points.reserve(samples + 1);
		for (int i = 0; i <= samples; ++i) {
			const float time = from + (to - from) * static_cast<float>(i) / static_cast<float>(samples);
			points.push_back(map.toScreen(time, curve.evaluate(time)));
		}
		draw->AddPolyline(points.Data, points.Size, color, thickness);
	}

	// Seçili anahtarın eğim tutamaçlarının ekrandaki yeri (yön eğimden, uzunluk sabit).
	ImVec2 handlePoint(const Mapping& map, const Keyframe& key, bool out) {
		const ImVec2 center = map.toScreen(key.time, key.value);
		const float slope = out ? key.outTangent : key.inTangent;
		ImVec2 direction(map.scaleX(), -slope * map.scaleY());
		const float length = std::sqrt(lengthSquared(direction));
		if (length < 1.0e-6f)
			direction = { 1.0f, 0.0f };
		else
			direction = { direction.x / length, direction.y / length };
		const float sign = out ? 1.0f : -1.0f;
		return center + ImVec2(direction.x * HandleLength * sign, direction.y * HandleLength * sign);
	}

	bool hasInHandle(const AnimationCurve& curve, int index) {
		return index > 0 && curve.getKey(static_cast<size_t>(index)).mode != CurveTangentMode::Constant;
	}

	bool hasOutHandle(const AnimationCurve& curve, int index) {
		return static_cast<size_t>(index) + 1 < curve.getKeyCount() && curve.getKey(static_cast<size_t>(index)).mode != CurveTangentMode::Constant;
	}

	EditResult drawEditor(AnimationCurve& curve) {
		EditResult result;
		EditorState& state = s_state;
		const auto commit = [&] {
			result.changed = result.activated = result.committed = true;
			state.fitPending = true;
		};
		if (state.selected >= static_cast<int>(curve.getKeyCount()))
			state.selected = -1;

		// Hazır eğriler: eğrinin şimdiki başı ve sonu arasında (anahtar yoksa 0..1).
		const bool hasRange = curve.getKeyCount() >= 2 && curve.getLength() > 1.0e-4f;
		const float startTime = hasRange ? curve.getStartTime() : 0.0f;
		const float endTime = hasRange ? curve.getEndTime() : 1.0f;
		const float startValue = hasRange ? curve.getKeys().front().value : 0.0f;
		float endValue = hasRange ? curve.getKeys().back().value : 1.0f;
		if (std::abs(endValue - startValue) < 1.0e-4f)
			endValue = startValue + 1.0f;
		const auto preset = [&](const char* label, const char* tooltip, AnimationCurve (*make)(float, float, float, float)) {
			if (ImGui::Button(label)) {
				const CurveWrapMode wrap = curve.wrapMode;
				curve = make(startTime, startValue, endTime, endValue);
				curve.wrapMode = wrap;
				state.selected = -1;
				commit();
			}
			if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
				ImGui::SetTooltip("%s", tooltip);
			ImGui::SameLine();
		};
		preset("Doğrusal", "Düz çizgi", &AnimationCurve::linear);
		preset("Yumuşak", "Yavaş başlar, yavaş biter", &AnimationCurve::easeInOut);
		preset("Hızlanan", "Yavaş başlar, hızlanarak biter", &AnimationCurve::easeIn);
		preset("Yavaşlayan", "Hızlı başlar, yavaşlayarak biter", &AnimationCurve::easeOut);
		ImGui::SetNextItemWidth(120.0f);
		int wrap = static_cast<int>(curve.wrapMode);
		if (ImGui::Combo("##wrap", &wrap, WrapNames, IM_ARRAYSIZE(WrapNames))) {
			curve.wrapMode = static_cast<CurveWrapMode>(wrap);
			commit();
		}
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("Eğrinin dışındaki zamanlarda: uçtaki değerde kalır, baştan tekrar eder ya da ileri geri gider.");
		ImGui::SameLine();
		if (ImGui::Button(ICON_FA_EXPAND))
			state.fitPending = true;
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
			ImGui::SetTooltip("Bütün eğriyi göster");

		// Izgara
		if (state.fitPending && state.drag == Drag::None) {
			state.view = fit(curve, 0.06f, 0.15f);
			state.fitPending = false;
		}
		const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x, 200.0f), 230.0f);
		ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool canvasHovered = ImGui::IsItemHovered();
		Mapping map{ ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), state.view };
		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(map.min, map.max, ImGui::GetColorU32(ImGuiCol_FrameBg), 3.0f);
		draw->PushClipRect(map.min, map.max, true);
		const ImU32 gridColor = ImGui::GetColorU32(ImGuiCol_Border, 0.6f);
		const ImU32 axisColor = ImGui::GetColorU32(ImGuiCol_Text, 0.35f);
		const ImU32 labelColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const float timeStep = niceStep(state.view.t1 - state.view.t0, 8.0f);
		for (float t = std::ceil(state.view.t0 / timeStep) * timeStep; t <= state.view.t1; t += timeStep) {
			const float x = map.toScreen(t, 0.0f).x;
			draw->AddLine(ImVec2(x, map.min.y), ImVec2(x, map.max.y), std::abs(t) < timeStep * 0.01f ? axisColor : gridColor);
			draw->AddText(ImVec2(x + 3.0f, map.max.y - ImGui::GetFontSize() - 2.0f), labelColor, std::format("{:g}", gridLabel(t, timeStep)).c_str());
		}
		const float valueStep = niceStep(state.view.v1 - state.view.v0, 5.0f);
		for (float v = std::ceil(state.view.v0 / valueStep) * valueStep; v <= state.view.v1; v += valueStep) {
			const float y = map.toScreen(0.0f, v).y;
			draw->AddLine(ImVec2(map.min.x, y), ImVec2(map.max.x, y), std::abs(v) < valueStep * 0.01f ? axisColor : gridColor);
			draw->AddText(ImVec2(map.min.x + 3.0f, y - ImGui::GetFontSize() - 1.0f), labelColor, std::format("{:g}", gridLabel(v, valueStep)).c_str());
		}
		// Eğri: anahtarların dışı (wrapMode) soluk.
		const ImU32 curveColor = ImGui::GetColorU32(ImVec4(0.45f, 0.75f, 1.0f, 1.0f));
		const ImU32 dimColor = ImGui::GetColorU32(ImVec4(0.45f, 0.75f, 1.0f, 0.35f));
		if (curve.getKeyCount() > 0) {
			drawCurve(draw, curve, map, state.view.t0, curve.getStartTime(), dimColor, 1.5f);
			drawCurve(draw, curve, map, curve.getStartTime(), curve.getEndTime(), curveColor, 2.0f);
			drawCurve(draw, curve, map, curve.getEndTime(), state.view.t1, dimColor, 1.5f);
		}

		// Fare: tutamaç, anahtar, boşluk
		const ImGuiIO& io = ImGui::GetIO();
		const ImVec2 mouse = io.MousePos;
		int hoveredKey = -1;
		Drag hoveredHandle = Drag::None;
		if (canvasHovered && state.drag == Drag::None) {
			if (state.selected >= 0) {
				const Keyframe& key = curve.getKey(static_cast<size_t>(state.selected));
				if (hasOutHandle(curve, state.selected) && lengthSquared(mouse - handlePoint(map, key, true)) < 49.0f)
					hoveredHandle = Drag::OutHandle;
				else if (hasInHandle(curve, state.selected) && lengthSquared(mouse - handlePoint(map, key, false)) < 49.0f)
					hoveredHandle = Drag::InHandle;
			}
			for (size_t i = 0; i < curve.getKeyCount() && hoveredHandle == Drag::None; ++i) {
				if (lengthSquared(mouse - map.toScreen(curve.getKey(i).time, curve.getKey(i).value)) < 64.0f)
					hoveredKey = static_cast<int>(i);
			}
		}
		if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			if (hoveredHandle != Drag::None) {
				state.drag = hoveredHandle;
				result.activated = true;
			}
			else if (hoveredKey >= 0) {
				state.selected = hoveredKey;
				state.drag = Drag::Key;
				const Keyframe& key = curve.getKey(static_cast<size_t>(hoveredKey));
				state.grabOffset = mouse - map.toScreen(key.time, key.value);
				result.activated = true;
			}
			else {
				state.selected = -1;
			}
		}
		if (canvasHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hoveredKey < 0 && hoveredHandle == Drag::None) {
			float time = 0.0f, value = 0.0f;
			map.toCurve(mouse, time, value);
			state.selected = static_cast<int>(curve.addKey(time, value));
			state.drag = Drag::None;
			commit();
		}
		if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hoveredKey >= 0) {
			state.selected = hoveredKey;
			ImGui::OpenPopup("##keyMenu");
		}

		// Sürükleme (görünüm sabit kalır; bırakınca anahtar dışarıdaysa yeniden sığdırılır)
		if (state.drag != Drag::None && state.selected >= 0) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				Keyframe key = curve.getKey(static_cast<size_t>(state.selected));
				const Keyframe before = key;
				if (state.drag == Drag::Key) {
					float time = 0.0f, value = 0.0f;
					map.toCurve(mouse - state.grabOffset, time, value);
					if (io.KeyCtrl) {
						const float snapTime = timeStep * 0.5f, snapValue = valueStep * 0.5f;
						time = std::round(time / snapTime) * snapTime;
						value = std::round(value / snapValue) * snapValue;
					}
					// Sıra değişmesin: komşularının arasında
					const float gap = std::max((state.view.t1 - state.view.t0) * 1.0e-3f, 1.0e-4f);
					const auto index = static_cast<size_t>(state.selected);
					if (index > 0)
						time = std::max(time, curve.getKey(index - 1).time + gap);
					if (index + 1 < curve.getKeyCount())
						time = std::min(time, curve.getKey(index + 1).time - gap);
					key.time = time;
					key.value = value;
				}
				else {
					const ImVec2 center = map.toScreen(key.time, key.value);
					float dx = mouse.x - center.x;
					const float dy = mouse.y - center.y;
					dx = state.drag == Drag::OutHandle ? std::max(dx, 1.0f) : std::min(dx, -1.0f);
					const float slope = (-dy / map.scaleY()) / (dx / map.scaleX());
					key.mode = CurveTangentMode::Free;
					key.inTangent = key.outTangent = std::clamp(slope, -1.0e4f, 1.0e4f);
				}
				if (!(key == before)) {
					state.selected = static_cast<int>(curve.setKey(static_cast<size_t>(state.selected), key));
					result.changed = true;
				}
			}
			else {
				state.drag = Drag::None;
				result.committed = true;
				const Keyframe& key = curve.getKey(static_cast<size_t>(state.selected));
				if (key.time < state.view.t0 || key.time > state.view.t1 || key.value < state.view.v0 || key.value > state.view.v1)
					state.fitPending = true;
			}
		}

		// Anahtarlar ve seçilinin tutamaçları
		const ImU32 handleColor = ImGui::GetColorU32(ImVec4(1.0f, 0.62f, 0.15f, 0.9f));
		if (state.selected >= 0) {
			const Keyframe& key = curve.getKey(static_cast<size_t>(state.selected));
			const ImVec2 center = map.toScreen(key.time, key.value);
			for (const bool out : { false, true }) {
				if (!(out ? hasOutHandle(curve, state.selected) : hasInHandle(curve, state.selected)))
					continue;
				const ImVec2 point = handlePoint(map, key, out);
				draw->AddLine(center, point, handleColor, 1.5f);
				const bool hot = hoveredHandle == (out ? Drag::OutHandle : Drag::InHandle) || state.drag == (out ? Drag::OutHandle : Drag::InHandle);
				draw->AddCircleFilled(point, hot ? 5.0f : 4.0f, handleColor);
			}
		}
		for (size_t i = 0; i < curve.getKeyCount(); ++i) {
			const ImVec2 center = map.toScreen(curve.getKey(i).time, curve.getKey(i).value);
			const bool selected = static_cast<int>(i) == state.selected;
			const float radius = selected || static_cast<int>(i) == hoveredKey ? 6.0f : 5.0f;
			const ImU32 color = selected ? ImGui::GetColorU32(ImVec4(1.0f, 0.62f, 0.15f, 1.0f)) : ImGui::GetColorU32(ImVec4(0.92f, 0.92f, 0.95f, 1.0f));
			draw->AddQuadFilled(center + ImVec2(0, -radius), center + ImVec2(radius, 0), center + ImVec2(0, radius), center + ImVec2(-radius, 0), color);
		}
		draw->PopClipRect();

		// Anahtarın sağ tık menüsü
		if (ImGui::BeginPopup("##keyMenu")) {
			if (state.selected >= 0) {
				Keyframe key = curve.getKey(static_cast<size_t>(state.selected));
				for (int mode = 0; mode < IM_ARRAYSIZE(ModeNames); ++mode) {
					if (ImGui::MenuItem(ModeNames[mode], nullptr, static_cast<int>(key.mode) == mode)) {
						key.mode = static_cast<CurveTangentMode>(mode);
						state.selected = static_cast<int>(curve.setKey(static_cast<size_t>(state.selected), key));
						commit();
					}
				}
				ImGui::Separator();
				if (ImGui::MenuItem(ICON_FA_TRASH "  Sil", "Delete")) {
					curve.removeKey(static_cast<size_t>(state.selected));
					state.selected = -1;
					commit();
				}
			}
			ImGui::EndPopup();
		}
		if (state.selected >= 0 && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !io.WantTextInput
			&& ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
			curve.removeKey(static_cast<size_t>(state.selected));
			state.selected = -1;
			commit();
		}

		// Seçili anahtarın değerleri
		if (state.selected >= 0) {
			Keyframe key = curve.getKey(static_cast<size_t>(state.selected));
			bool edited = false;
			const auto field = [&](const char* label, const char* id, float& value, float speed) {
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(label);
				ImGui::SameLine();
				ImGui::SetNextItemWidth(80.0f);
				const bool changed = ImGui::DragFloat(id, &value, speed, 0.0f, 0.0f, "%.3f");
				result.track(changed);
				edited |= changed;
				ImGui::SameLine();
			};
			field("Zaman", "##time", key.time, 0.01f);
			field("Değer", "##value", key.value, 0.01f);
			ImGui::SetNextItemWidth(100.0f);
			int mode = static_cast<int>(key.mode);
			if (ImGui::Combo("##mode", &mode, ModeNames, IM_ARRAYSIZE(ModeNames))) {
				key.mode = static_cast<CurveTangentMode>(mode);
				edited = true;
				result.changed = result.activated = result.committed = true;
			}
			if (key.mode == CurveTangentMode::Free) {
				ImGui::SameLine();
				field("Giriş", "##in", key.inTangent, 0.02f);
				field("Çıkış", "##out", key.outTangent, 0.02f);
			}
			else {
				ImGui::SameLine();
			}
			if (ImGui::Button(ICON_FA_TRASH)) {
				curve.removeKey(static_cast<size_t>(state.selected));
				state.selected = -1;
				commit();
			}
			else if (edited) {
				state.selected = static_cast<int>(curve.setKey(static_cast<size_t>(state.selected), key));
			}
		}
		else {
			ImGui::AlignTextToFramePadding();
			ImGui::TextDisabled("%zu anahtar", curve.getKeyCount());
		}
		ImGui::TextDisabled("Çift tık: anahtar ekle  |  Sürükle: taşı (Ctrl: adımlı)  |  Sağ tık: mod  |  Delete: sil");
		return result;
	}
}

EditResult Editor::drawCurveField(const char* id, AnimationCurve& curve) {
	EditResult result;
	ImGui::PushID(id);
	const ImVec2 size(std::max(ImGui::GetContentRegionAvail().x, 40.0f), ImGui::GetFrameHeight());
	if (ImGui::InvisibleButton("##preview", size)) {
		s_state = {};
		ImGui::OpenPopup("##curveEditor");
	}
	const bool hovered = ImGui::IsItemHovered();
	const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(min, max, ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
	if (curve.getKeyCount() > 0) {
		const Mapping map{ ImVec2(min.x + 3.0f, min.y + 3.0f), ImVec2(max.x - 3.0f, max.y - 3.0f), fit(curve, 0.0f, 0.0f) };
		draw->PushClipRect(min, max, true);
		drawCurve(draw, curve, map, curve.getStartTime(), curve.getEndTime(), ImGui::GetColorU32(ImVec4(0.45f, 0.75f, 1.0f, 1.0f)), 1.5f);
		draw->PopClipRect();
	}
	if (hovered && ImGui::IsMouseHoveringRect(min, max))
		ImGui::SetTooltip("%zu anahtar, %.2f sn. Düzenlemek için tıklayın.", curve.getKeyCount(), curve.getLength());
	ImGui::SetNextWindowSize(ImVec2(600.0f, 0.0f), ImGuiCond_Appearing);
	if (ImGui::BeginPopup("##curveEditor")) {
		result |= drawEditor(curve);
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return result;
}
