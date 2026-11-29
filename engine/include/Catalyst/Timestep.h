#pragma once

namespace Catalyst {
	// Bir frame'in süresi. Saniye cinsinden float olarak taşınır; float'a örtük dönüşür.
	class Timestep {
	public:
		constexpr Timestep(float seconds = 0.0f) : m_seconds(seconds) {}

		constexpr float getSeconds() const { return m_seconds; }
		constexpr float getMilliseconds() const { return m_seconds * 1000.0f; }

		constexpr operator float() const { return m_seconds; }
	private:
		float m_seconds;
	};
}
