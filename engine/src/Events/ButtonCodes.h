#pragma once
#include <cstdint>

namespace Catalyst {
	using KeyCode = uint16_t;

	namespace Key {
		enum : KeyCode {
			Space = 32,
			Escape = 256,
			Enter = 257,
			Tab = 258,
			Backspace = 259,
			Insert = 260,
			Delete = 261,
			Right = 262,
			Left = 263,
			Down = 264,
			Up = 265,

			A = 65, B = 66, C = 67, D = 68, E = 69, F = 70, G = 71, H = 72, I = 73,
			J = 74, K = 75, L = 76, M = 77, N = 78, O = 79, P = 80, Q = 81, R = 82,
			S = 83, T = 84, U = 85, V = 86, W = 87, X = 88, Y = 89, Z = 90
		};
	}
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

			ButtonLast = Button7,
			ButtonLeft = Button0,
			ButtonRight = Button1,
			ButtonMiddle = Button2
		};
	}
}
