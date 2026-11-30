#pragma once
#include "Catalyst/Export.h"
#include "Catalyst/GamepadCodes.h"
#include "Catalyst/KeyCodes.h"
#include "Catalyst/Math/Vector2.h"
#include "Catalyst/MouseCodes.h"

#include <string_view>

namespace Catalyst {
	// Oyunun girdisi (Unity'deki Input sınıfının karşılığı). Editörde oyun girdiyi yalnızca Play'de ve Oyun görünümü odaktayken
	// görür (Inspector'da yazarken tuşlar oyuna gitmez); fare konumu Oyun görünümünün sol üst köşesine göredir.
	//
	// Action'lar (önerilen): tuşlar yerine anlamlar. Proje Ayarları > Girdi'de tanımlanır; aynı action'ı klavye ve gamepad
	// birlikte tetikler. Varsayılanlar: Move (WASD, oklar, sol çubuk), Look (fare, sağ çubuk), Jump (Space, A),
	// Fire (sol fare, sağ tetik), Sprint (Sol Shift, sol çubuğa basma).
	//
	//   Vector2 move = Input::getActionVector("Move");                 // x sağ, y ileri; boyu en çok 1
	//   getTransform().translate(Vector3(move.x, 0.0f, -move.y) * speed * ts, Space::World);   // ileri -Z
	//   if (Input::isActionDown("Jump")) zipla();
	//
	// Doğrudan tuşlar: isKeyDown (bu frame basıldı), isKeyHeld (basılı tutuluyor), isKeyUp (bu frame bırakıldı).
	class CATALYST_API Input {
	public:
		// --- Action'lar ---
		static bool isActionDown(std::string_view action);
		static bool isActionHeld(std::string_view action);
		static bool isActionUp(std::string_view action);
		// Button: 0..1 (tetikler kısmen); Axis: -1..1.
		static float getActionValue(std::string_view action);
		// Vector2 action'lar (Move, Look): x sağ, y yukarı/ileri.
		static Vector2 getActionVector(std::string_view action);

		// --- Klavye ve fare ---
		static bool isKeyDown(KeyCode key);
		static bool isKeyHeld(KeyCode key);
		static bool isKeyUp(KeyCode key);
		static bool isMouseButtonDown(MouseCode button);
		static bool isMouseButtonHeld(MouseCode button);
		static bool isMouseButtonUp(MouseCode button);
		// Oyun görüntüsünün sol üst köşesine göre, piksel.
		static Vector2 getMousePosition();
		// Bu frame'deki fare hareketi (piksel).
		static Vector2 getMouseMovement();
		// Bu frame'deki tekerlek hareketi (y: dikey tekerlek).
		static Vector2 getMouseScroll();

		// --- Gamepad (0: ilk bağlanan; en çok 4) ---
		static bool isGamepadConnected(int gamepad = 0);
		static bool isGamepadButtonDown(GamepadButtonCode button, int gamepad = 0);
		static bool isGamepadButtonHeld(GamepadButtonCode button, int gamepad = 0);
		static bool isGamepadButtonUp(GamepadButtonCode button, int gamepad = 0);
		// Çubuklar -1..1 (sağ ve yukarı pozitif), tetikler 0..1. Ölü bölge uygulanmaz (action'larda uygulanır).
		static float getGamepadAxis(GamepadAxisCode axis, int gamepad = 0);
	};
}
