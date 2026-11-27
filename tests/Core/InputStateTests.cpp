#include <doctest/doctest.h>
#include "Core/Input/InputState.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

using namespace Catalyst;

TEST_SUITE("InputState") {
	TEST_CASE("başlangıçta hiçbir tuş basılı değil") {
		InputState input;
		CHECK_FALSE(input.isKeyDown(Key::Space));
		CHECK_FALSE(input.isKeyHeld(Key::Space));
		CHECK_FALSE(input.isKeyUp(Key::Space));
	}

	TEST_CASE("isKeyDown yalnızca basıldığı frame'de true döner") {
		InputState input;

		input.beginFrame();
		input.pressKey(Key::Space);
		CHECK(input.isKeyDown(Key::Space));
		CHECK(input.isKeyHeld(Key::Space));
		CHECK_FALSE(input.isKeyUp(Key::Space));

		input.beginFrame();	// sonraki frame, tuş hâlâ basılı
		CHECK_FALSE(input.isKeyDown(Key::Space));
		CHECK(input.isKeyHeld(Key::Space));
	}

	TEST_CASE("isKeyUp yalnızca bırakıldığı frame'de true döner") {
		InputState input;
		input.beginFrame();
		input.pressKey(Key::A);
		input.beginFrame();
		input.releaseKey(Key::A);

		CHECK(input.isKeyUp(Key::A));
		CHECK_FALSE(input.isKeyHeld(Key::A));

		input.beginFrame();
		CHECK_FALSE(input.isKeyUp(Key::A));
	}

	TEST_CASE("aynı frame içinde basılıp bırakılan tuş kaybolmaz") {
		InputState input;
		input.beginFrame();
		input.pressKey(Key::E);
		input.releaseKey(Key::E);

		CHECK(input.isKeyDown(Key::E));
		CHECK(input.isKeyUp(Key::E));
		CHECK_FALSE(input.isKeyHeld(Key::E));
	}

	TEST_CASE("tekrar (repeat) olayları yeni basış sayılmaz") {
		InputState input;
		input.beginFrame();
		input.pressKey(Key::W);
		input.beginFrame();
		input.pressKey(Key::W, /*isRepeat*/ true);
		input.pressKey(Key::W, /*isRepeat*/ true);

		CHECK_FALSE(input.isKeyDown(Key::W));
		CHECK(input.isKeyHeld(Key::W));
	}

	TEST_CASE("basılı değilken gelen bırakma olayı Up üretmez") {
		InputState input;
		input.beginFrame();
		input.releaseKey(Key::Q);
		CHECK_FALSE(input.isKeyUp(Key::Q));
	}

	TEST_CASE("olaylar durum tablosuna yansır") {
		InputState input;
		input.beginFrame();
		KeyPressedEvent pressed(Key::Escape, false);
		input.onEvent(pressed);
		MouseButtonPressedEvent click(Mouse::ButtonLeft);
		input.onEvent(click);

		CHECK(input.isKeyDown(Key::Escape));
		CHECK(input.isMouseButtonDown(Mouse::ButtonLeft));
		CHECK(input.isMouseButtonHeld(Mouse::ButtonLeft));
		CHECK_FALSE(pressed.handled);	// InputState olayı tüketmez
	}

	TEST_CASE("fare delta'sı frame içinde birikir, frame başında sıfırlanır") {
		InputState input;
		input.beginFrame();
		input.moveMouse({ 100.0f, 100.0f });	// ilk konum: delta yok
		CHECK(input.getMouseDelta() == glm::vec2(0.0f));

		input.beginFrame();
		input.moveMouse({ 110.0f, 95.0f });
		input.moveMouse({ 115.0f, 90.0f });
		CHECK(input.getMouseDelta() == glm::vec2(15.0f, -10.0f));
		CHECK(input.getMousePosition() == glm::vec2(115.0f, 90.0f));

		input.beginFrame();
		CHECK(input.getMouseDelta() == glm::vec2(0.0f));
		CHECK(input.getMousePosition() == glm::vec2(115.0f, 90.0f));
	}

	TEST_CASE("scroll frame içinde birikir") {
		InputState input;
		input.beginFrame();
		MouseScrolledEvent first(0.0f, 1.0f), second(0.0f, 2.0f);
		input.onEvent(first);
		input.onEvent(second);
		CHECK(input.getMouseScroll().y == doctest::Approx(3.0f));

		input.beginFrame();
		CHECK(input.getMouseScroll().y == doctest::Approx(0.0f));
	}

	TEST_CASE("releaseAll basılı tuşları bırakır (odak kaybı)") {
		InputState input;
		input.beginFrame();
		input.pressKey(Key::LeftShift);
		input.pressMouseButton(Mouse::ButtonRight);
		input.releaseAll();

		CHECK_FALSE(input.isKeyHeld(Key::LeftShift));
		CHECK_FALSE(input.isMouseButtonHeld(Mouse::ButtonRight));
	}

	TEST_CASE("aralık dışı kodlar güvenle yok sayılır") {
		InputState input;
		input.beginFrame();
		input.pressKey(static_cast<KeyCode>(Key::Count + 10));
		input.pressMouseButton(static_cast<MouseCode>(Mouse::ButtonCount + 1));
		CHECK_FALSE(input.isKeyHeld(static_cast<KeyCode>(Key::Count + 10)));
		CHECK_FALSE(input.isMouseButtonHeld(static_cast<MouseCode>(Mouse::ButtonCount + 1)));
	}
}
