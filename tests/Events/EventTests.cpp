#include <doctest/doctest.h>
#include "Events/ApplicationEvent.h"
#include "Events/KeyEvent.h"
#include "Events/MouseEvent.h"

using namespace Catalyst;

TEST_SUITE("Event") {
	TEST_CASE("dispatch yalnızca eşleşen tipte çağırır ve handled'ı işaretler") {
		KeyPressedEvent event(Key::A, false);
		EventDispatcher dispatcher(event);

		bool mouseCalled = false;
		CHECK_FALSE(dispatcher.dispatch<MouseMovedEvent>([&](MouseMovedEvent&) { mouseCalled = true; return true; }));
		CHECK_FALSE(mouseCalled);
		CHECK_FALSE(event.handled);

		KeyCode received = 0;
		CHECK(dispatcher.dispatch<KeyPressedEvent>([&](KeyPressedEvent& e) { received = e.getKeyCode(); return true; }));
		CHECK(received == Key::A);
		CHECK(event.handled);
	}

	TEST_CASE("handler false dönerse olay handled olmaz, önceki handled korunur") {
		WindowCloseEvent event;
		EventDispatcher dispatcher(event);
		dispatcher.dispatch<WindowCloseEvent>([](WindowCloseEvent&) { return false; });
		CHECK_FALSE(event.handled);

		event.handled = true;
		dispatcher.dispatch<WindowCloseEvent>([](WindowCloseEvent&) { return false; });
		CHECK(event.handled);
	}

	TEST_CASE("kategoriler") {
		KeyTypedEvent typed('a');
		CHECK(typed.isInCategory(EventCategoryInput));
		CHECK(typed.isInCategory(EventCategoryKeyboard));
		CHECK_FALSE(typed.isInCategory(EventCategoryMouse));

		MouseButtonPressedEvent click(Mouse::ButtonLeft);
		CHECK(click.isInCategory(EventCategoryMouse));
		CHECK(click.isInCategory(EventCategoryMouseButton));
		CHECK(click.isInCategory(EventCategoryInput));

		MouseMovedEvent moved(1.0f, 2.0f);
		CHECK_FALSE(moved.isInCategory(EventCategoryMouseButton));

		FramebufferResizeEvent resize(800, 600);
		CHECK(resize.isInCategory(EventCategoryApplication));
		CHECK_FALSE(resize.isInCategory(EventCategoryInput));
	}

	TEST_CASE("tip ve isim") {
		WindowMinimizeEvent minimized(true);
		CHECK(minimized.getEventType() == EventType::WindowMinimize);
		CHECK(std::string(minimized.getName()) == "WindowMinimize");
		CHECK(minimized.isMinimized());
		CHECK(FramebufferResizeEvent(1920, 1080).toString() == "FramebufferResize: 1920x1080");
	}
}
