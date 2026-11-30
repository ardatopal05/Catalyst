#pragma once
#include <cstdint>

namespace Catalyst {
	// Gamepad tuşları (Xbox düzenine göre isimlendirilmiş; PlayStation'da A = Çarpı, B = Daire, X = Kare, Y = Üçgen).
	// Değerler GLFW'nin gamepad tuş kodlarıyla aynıdır.
	using GamepadButtonCode = uint8_t;

	namespace GamepadButton {
		enum : GamepadButtonCode {
			A           = 0,
			B           = 1,
			X           = 2,
			Y           = 3,
			LeftBumper  = 4,
			RightBumper = 5,
			Back        = 6,
			Start       = 7,
			Guide       = 8,
			LeftThumb   = 9,	// sol çubuğa basma
			RightThumb  = 10,
			DPadUp      = 11,
			DPadRight   = 12,
			DPadDown    = 13,
			DPadLeft    = 14,

			Count       = 15,
		};
	}

	// Gamepad eksenleri. Çubuklar -1..1 (sağ ve yukarı pozitif), tetikler 0..1.
	using GamepadAxisCode = uint8_t;

	namespace GamepadAxis {
		enum : GamepadAxisCode {
			LeftX        = 0,
			LeftY        = 1,
			RightX       = 2,
			RightY       = 3,
			LeftTrigger  = 4,
			RightTrigger = 5,

			Count        = 6,
		};
	}
}
