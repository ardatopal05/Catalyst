#pragma once
#include <cstdint>

namespace Catalyst {
	// Değerler GLFW'nin fare tuşu kodlarıyla aynıdır (çeviri gerektirmez).
	using MouseCode = uint16_t;

	namespace Mouse {
		enum : MouseCode {
			Button0 = 0,
			Button1 = 1,
			Button2 = 2,
			Button3 = 3,
			Button4 = 4,
			Button5 = 5,
			Button6 = 6,
			Button7 = 7,

			ButtonLast   = Button7,
			ButtonLeft   = Button0,
			ButtonRight  = Button1,
			ButtonMiddle = Button2
		};

		constexpr uint32_t ButtonCount = ButtonLast + 1;
	}
}
