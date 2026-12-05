#include "Renderer/Atmosphere.h"

#include <algorithm>
#include <cmath>

using namespace Catalyst;

AtmosphereParams AtmosphereParams::earth(float haze) {
	haze = std::max(haze, 0.0f);
	AtmosphereParams params;
	params.rayleighScattering = glm::vec4(5.802e-3f, 13.558e-3f, 33.1e-3f, 8.0f);
	params.mieScattering = glm::vec4(glm::vec3(3.996e-3f * haze), 1.2f);
	params.mieExtinction = glm::vec4(glm::vec3(4.40e-3f * haze), 0.8f);
	params.ozoneAbsorption = glm::vec4(0.650e-3f, 1.881e-3f, 0.085e-3f, 25.0f);
	params.radii = glm::vec4(BottomRadius, TopRadius, 15.0f, 0.3f);
	return params;
}

float Atmosphere::altitudeKm(float worldY) {
	return std::max(worldY, 0.0f) * 0.001f;
}

namespace {
	// Işının (origin, direction) r yarıçaplı küreyle (merkez orijinde) en yakın ileri kesişimi; yoksa -1.
	float raySphere(const glm::vec3& origin, const glm::vec3& direction, float radius) {
		const float b = glm::dot(origin, direction);
		const float c = glm::dot(origin, origin) - radius * radius;
		const float discriminant = b * b - c;
		if (discriminant < 0.0f)
			return -1.0f;
		const float root = std::sqrt(discriminant);
		const float nearT = -b - root;
		const float farT = -b + root;
		return nearT >= 0.0f ? nearT : (farT >= 0.0f ? farT : -1.0f);
	}

	glm::vec3 extinctionAt(const AtmosphereParams& atmosphere, float heightKm) {
		const float rayleigh = std::exp(-heightKm / atmosphere.rayleighScattering.w);
		const float mie = std::exp(-heightKm / atmosphere.mieScattering.w);
		const float ozone = std::max(0.0f, 1.0f - std::abs(heightKm - atmosphere.ozoneAbsorption.w) / atmosphere.radii.z);
		return glm::vec3(atmosphere.rayleighScattering) * rayleigh + glm::vec3(atmosphere.mieExtinction) * mie
			+ glm::vec3(atmosphere.ozoneAbsorption) * ozone;
	}
}

glm::vec3 Atmosphere::transmittance(const AtmosphereParams& atmosphere, float altitude, const glm::vec3& direction) {
	const float bottom = atmosphere.radii.x;
	const float top = atmosphere.radii.y;
	const glm::vec3 origin(0.0f, bottom + std::clamp(altitude, 0.0f, top - bottom - 0.01f), 0.0f);
	const glm::vec3 dir = glm::normalize(direction);
	// Yer, ışının önündeyse güneş görünmez (ufkun altında).
	if (raySphere(origin, dir, bottom) > 0.0f)
		return glm::vec3(0.0f);
	const float distance = raySphere(origin, dir, top);
	if (distance <= 0.0f)
		return glm::vec3(1.0f);
	constexpr int Steps = 64;
	const float step = distance / static_cast<float>(Steps);
	glm::vec3 opticalDepth(0.0f);
	for (int i = 0; i < Steps; ++i) {
		const glm::vec3 position = origin + dir * ((static_cast<float>(i) + 0.5f) * step);
		opticalDepth += extinctionAt(atmosphere, glm::length(position) - bottom) * step;
	}
	return glm::exp(-opticalDepth);
}

float Atmosphere::sunSolidAngle(float angularDiameterDegrees) {
	const float radius = glm::radians(std::max(angularDiameterDegrees, 0.01f) * 0.5f);
	return 2.0f * glm::pi<float>() * (1.0f - std::cos(radius));
}
