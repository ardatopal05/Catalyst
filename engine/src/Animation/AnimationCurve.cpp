#include "Catalyst/AnimationCurve.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

namespace {
	constexpr float MinimumGap = 1.0e-5f;	// iki anahtar arasındaki en küçük zaman farkı

	bool isFinite(const Keyframe& key) {
		return std::isfinite(key.time) && std::isfinite(key.value);
	}

	float slope(const Keyframe& a, const Keyframe& b) {
		const float duration = b.time - a.time;
		return duration > MinimumGap ? (b.value - a.value) / duration : 0.0f;
	}
}

AnimationCurve::AnimationCurve(std::initializer_list<Keyframe> keys) {
	setKeys(std::vector<Keyframe>(keys));
}

float AnimationCurve::getStartTime() const {
	return m_keys.empty() ? 0.0f : m_keys.front().time;
}

float AnimationCurve::getEndTime() const {
	return m_keys.empty() ? 0.0f : m_keys.back().time;
}

float AnimationCurve::evaluate(float time) const {
	if (m_keys.empty())
		return 0.0f;
	if (m_keys.size() == 1 || !std::isfinite(time))
		return m_keys.front().value;
	const float start = m_keys.front().time;
	const float length = m_keys.back().time - start;
	if (length > MinimumGap && (time < start || time > start + length)) {
		if (wrapMode == CurveWrapMode::Loop) {
			time = start + std::fmod(time - start, length);
			if (time < start)
				time += length;
		}
		else if (wrapMode == CurveWrapMode::PingPong) {
			float offset = std::fmod(time - start, 2.0f * length);
			if (offset < 0.0f)
				offset += 2.0f * length;
			time = start + (offset > length ? 2.0f * length - offset : offset);
		}
	}
	if (time <= start)
		return m_keys.front().value;
	if (time >= m_keys.back().time)
		return m_keys.back().value;

	const auto next = std::upper_bound(m_keys.begin(), m_keys.end(), time, [](float t, const Keyframe& key) { return t < key.time; });
	const Keyframe& b = *next;
	const Keyframe& a = *(next - 1);
	const float duration = b.time - a.time;
	if (duration <= MinimumGap || a.mode == CurveTangentMode::Constant || b.mode == CurveTangentMode::Constant)
		return a.value;
	// Hermite: uçlarda değerler, eğimler aralığın süresiyle ölçeklenir.
	const float s = (time - a.time) / duration;
	const float s2 = s * s, s3 = s2 * s;
	return (2.0f * s3 - 3.0f * s2 + 1.0f) * a.value + (s3 - 2.0f * s2 + s) * duration * a.outTangent + (-2.0f * s3 + 3.0f * s2) * b.value
		+ (s3 - s2) * duration * b.inTangent;
}

size_t AnimationCurve::addKey(float time, float value, CurveTangentMode mode) {
	Keyframe key;
	key.time = time;
	key.value = value;
	key.mode = mode;
	return addKey(key);
}

size_t AnimationCurve::addKey(const Keyframe& key) {
	if (!isFinite(key))
		return m_keys.size();
	const auto at = std::lower_bound(m_keys.begin(), m_keys.end(), key.time, [](const Keyframe& existing, float t) { return existing.time < t; });
	size_t index = static_cast<size_t>(at - m_keys.begin());
	if (at != m_keys.end() && std::abs(at->time - key.time) <= MinimumGap)
		m_keys[index] = key;	// aynı zamanda anahtar: yerine
	else
		m_keys.insert(at, key);
	updateTangents();
	return index;
}

void AnimationCurve::removeKey(size_t index) {
	if (index >= m_keys.size())
		return;
	m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(index));
	updateTangents();
}

size_t AnimationCurve::setKey(size_t index, const Keyframe& key) {
	if (index >= m_keys.size() || !isFinite(key))
		return index;
	m_keys.erase(m_keys.begin() + static_cast<std::ptrdiff_t>(index));
	return addKey(key);
}

void AnimationCurve::setKeys(std::vector<Keyframe> keys) {
	std::erase_if(keys, [](const Keyframe& key) { return !isFinite(key); });
	std::stable_sort(keys.begin(), keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.time < b.time; });
	// Aynı zamanlı anahtarlardan sonuncusu kalır.
	m_keys.clear();
	for (const Keyframe& key : keys) {
		if (!m_keys.empty() && std::abs(m_keys.back().time - key.time) <= MinimumGap)
			m_keys.back() = key;
		else
			m_keys.push_back(key);
	}
	updateTangents();
}

void AnimationCurve::clear() {
	m_keys.clear();
}

void AnimationCurve::updateTangents() {
	const size_t count = m_keys.size();
	for (size_t i = 0; i < count; ++i) {
		Keyframe& key = m_keys[i];
		switch (key.mode) {
		case CurveTangentMode::Smooth: {
			// Uçlarda ve yön değiştiren (tepe/çukur) anahtarlarda düz; diğerlerinde komşuların arasındaki eğim, iki yanındaki
			// aralığın eğiminin 3 katıyla sınırlı (Fritsch-Carlson): tekdüze anahtarlar arasında eğri taşmaz.
			float tangent = 0.0f;
			if (i > 0 && i + 1 < count) {
				const Keyframe& previous = m_keys[i - 1];
				const Keyframe& next = m_keys[i + 1];
				const float before = slope(previous, key);
				const float after = slope(key, next);
				if (before * after > 0.0f) {
					const float limit = 3.0f * std::min(std::abs(before), std::abs(after));
					tangent = std::clamp(slope(previous, next), -limit, limit);
				}
			}
			key.inTangent = key.outTangent = tangent;
			break;
		}
		case CurveTangentMode::Linear:
			key.inTangent = i > 0 ? slope(m_keys[i - 1], key) : (i + 1 < count ? slope(key, m_keys[i + 1]) : 0.0f);
			key.outTangent = i + 1 < count ? slope(key, m_keys[i + 1]) : key.inTangent;
			break;
		case CurveTangentMode::Constant:
			key.inTangent = key.outTangent = 0.0f;
			break;
		case CurveTangentMode::Free:
			if (!std::isfinite(key.inTangent))
				key.inTangent = 0.0f;
			if (!std::isfinite(key.outTangent))
				key.outTangent = 0.0f;
			break;
		}
	}
}

// --- Hazır eğriler ---

AnimationCurve AnimationCurve::constant(float startTime, float endTime, float value) {
	return AnimationCurve({ { startTime, value, 0.0f, 0.0f, CurveTangentMode::Linear }, { endTime, value, 0.0f, 0.0f, CurveTangentMode::Linear } });
}

AnimationCurve AnimationCurve::linear(float startTime, float startValue, float endTime, float endValue) {
	return AnimationCurve({ { startTime, startValue, 0.0f, 0.0f, CurveTangentMode::Linear }, { endTime, endValue, 0.0f, 0.0f, CurveTangentMode::Linear } });
}

AnimationCurve AnimationCurve::easeInOut(float startTime, float startValue, float endTime, float endValue) {
	return AnimationCurve({ { startTime, startValue }, { endTime, endValue } });	// iki Smooth anahtar: uçlarda düz
}

AnimationCurve AnimationCurve::easeIn(float startTime, float startValue, float endTime, float endValue) {
	const float duration = endTime - startTime;
	const float tangent = duration > MinimumGap ? 2.0f * (endValue - startValue) / duration : 0.0f;
	return AnimationCurve({ { startTime, startValue, 0.0f, 0.0f, CurveTangentMode::Free }, { endTime, endValue, tangent, tangent, CurveTangentMode::Free } });
}

AnimationCurve AnimationCurve::easeOut(float startTime, float startValue, float endTime, float endValue) {
	const float duration = endTime - startTime;
	const float tangent = duration > MinimumGap ? 2.0f * (endValue - startValue) / duration : 0.0f;
	return AnimationCurve({ { startTime, startValue, tangent, tangent, CurveTangentMode::Free }, { endTime, endValue, 0.0f, 0.0f, CurveTangentMode::Free } });
}
