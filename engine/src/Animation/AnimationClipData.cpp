#include "Animation/AnimationClipData.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

namespace {
	glm::vec4 normalizeQuaternion(const glm::vec4& q) {
		const float length = std::sqrt(glm::dot(q, q));
		return length > 1.0e-8f ? q / length : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
	}

	// İki quaternion arasında küresel doğrusal geçiş (kısa yoldan).
	glm::vec4 slerp(glm::vec4 a, glm::vec4 b, float t) {
		float cosine = glm::dot(a, b);
		if (cosine < 0.0f) {
			b = -b;
			cosine = -cosine;
		}
		if (cosine > 0.9995f)
			return normalizeQuaternion(a + (b - a) * t);
		const float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f));
		const float sine = std::sin(angle);
		return (a * std::sin((1.0f - t) * angle) + b * std::sin(t * angle)) / sine;
	}
}

glm::vec4 AnimationClipData::sample(const AnimationChannel& channel, float time) {
	const std::vector<float>& times = channel.times;
	const bool cubic = channel.interpolation == AnimationInterpolation::CubicSpline;
	const size_t stride = cubic ? 3 : 1;
	const size_t keys = std::min(times.size(), channel.values.size() / stride);
	const bool rotation = channel.property == AnimationProperty::Rotation;
	const glm::vec4 fallback = rotation ? glm::vec4(0.0f, 0.0f, 0.0f, 1.0f) : (channel.property == AnimationProperty::Scale ? glm::vec4(1.0f) : glm::vec4(0.0f));
	if (keys == 0)
		return fallback;
	const auto value = [&](size_t key) { return channel.values[key * stride + (cubic ? 1 : 0)]; };
	if (keys == 1 || time <= times.front())
		return rotation ? normalizeQuaternion(value(0)) : value(0);
	if (time >= times[keys - 1])
		return rotation ? normalizeQuaternion(value(keys - 1)) : value(keys - 1);

	// time'dan büyük ilk anahtar: aralık [next - 1, next]
	const size_t next = static_cast<size_t>(std::upper_bound(times.begin(), times.begin() + static_cast<std::ptrdiff_t>(keys), time) - times.begin());
	const size_t previous = next - 1;
	const float start = times[previous];
	const float duration = times[next] - start;
	const float t = duration > 0.0f ? std::clamp((time - start) / duration, 0.0f, 1.0f) : 0.0f;

	switch (channel.interpolation) {
	case AnimationInterpolation::Step:
		return rotation ? normalizeQuaternion(value(previous)) : value(previous);
	case AnimationInterpolation::Linear:
		return rotation ? slerp(normalizeQuaternion(value(previous)), normalizeQuaternion(value(next)), t) : glm::mix(value(previous), value(next), t);
	case AnimationInterpolation::CubicSpline: {
		// Hermite: p0 + çıkış teğeti (b0), p1 + giriş teğeti (a1); teğetler zaman aralığıyla ölçeklenir (glTF eki C).
		const glm::vec4 p0 = channel.values[previous * 3 + 1];
		const glm::vec4 b0 = channel.values[previous * 3 + 2] * duration;
		const glm::vec4 p1 = channel.values[next * 3 + 1];
		const glm::vec4 a1 = channel.values[next * 3] * duration;
		const float t2 = t * t, t3 = t2 * t;
		const glm::vec4 result = (2.0f * t3 - 3.0f * t2 + 1.0f) * p0 + (t3 - 2.0f * t2 + t) * b0 + (-2.0f * t3 + 3.0f * t2) * p1 + (t3 - t2) * a1;
		return rotation ? normalizeQuaternion(result) : result;
	}
	}
	return fallback;
}

void AnimationClipData::computeLength() {
	length = 0.0f;
	for (const AnimationChannel& channel : channels) {
		if (!channel.times.empty())
			length = std::max(length, channel.times.back());
	}
}
