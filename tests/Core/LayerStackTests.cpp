#include <doctest/doctest.h>
#include "Core/LayerStack.h"

#include <memory>
#include <string>
#include <vector>

using namespace Catalyst;

namespace {
	std::unique_ptr<Layer> makeLayer(const std::string& name) { return std::make_unique<Layer>(name); }

	std::vector<std::string> order(const LayerStack& stack) {
		std::vector<std::string> names;
		for (size_t i = 0; i < stack.size(); ++i)
			names.push_back(stack[i]->getName());
		return names;
	}
}

TEST_SUITE("LayerStack") {
	TEST_CASE("layer'lar eklenme sırasıyla alttan üste dizilir") {
		LayerStack stack;
		stack.pushLayer(makeLayer("A"));
		stack.pushLayer(makeLayer("B"));
		CHECK(order(stack) == std::vector<std::string>{ "A", "B" });
	}

	TEST_CASE("overlay'ler her zaman normal layer'ların üstünde kalır") {
		LayerStack stack;
		stack.pushOverlay(makeLayer("ImGui"));
		stack.pushLayer(makeLayer("Game"));
		stack.pushOverlay(makeLayer("Debug"));
		stack.pushLayer(makeLayer("Background"));

		CHECK(order(stack) == std::vector<std::string>{ "Game", "Background", "ImGui", "Debug" });
		CHECK(stack.getOverlayCount() == 2);
	}

	TEST_CASE("popLayer sahipliği geri verir ve sırayı korur") {
		LayerStack stack;
		stack.pushLayer(makeLayer("A"));
		Layer* b = stack.pushLayer(makeLayer("B"));
		stack.pushOverlay(makeLayer("O"));

		std::unique_ptr<Layer> popped = stack.popLayer(b);
		REQUIRE(popped != nullptr);
		CHECK(popped->getName() == "B");
		CHECK(order(stack) == std::vector<std::string>{ "A", "O" });

		// Overlay sınırı da doğru kaymalı: yeni layer overlay'in altına girer.
		stack.pushLayer(makeLayer("C"));
		CHECK(order(stack) == std::vector<std::string>{ "A", "C", "O" });
	}

	TEST_CASE("popLayer overlay'i, popOverlay normal layer'ı çıkarmaz") {
		LayerStack stack;
		Layer* layer = stack.pushLayer(makeLayer("L"));
		Layer* overlay = stack.pushOverlay(makeLayer("O"));

		CHECK(stack.popLayer(overlay) == nullptr);
		CHECK(stack.popOverlay(layer) == nullptr);
		CHECK(stack.size() == 2);

		CHECK(stack.popOverlay(overlay) != nullptr);
		CHECK(order(stack) == std::vector<std::string>{ "L" });
	}

	TEST_CASE("popTop en üstten başlayarak boşaltır") {
		LayerStack stack;
		stack.pushLayer(makeLayer("A"));
		stack.pushLayer(makeLayer("B"));
		stack.pushOverlay(makeLayer("O"));

		CHECK(stack.popTop()->getName() == "O");
		CHECK(stack.popTop()->getName() == "B");
		stack.pushOverlay(makeLayer("O2"));
		stack.pushLayer(makeLayer("C"));
		CHECK(order(stack) == std::vector<std::string>{ "A", "C", "O2" });

		while (!stack.empty())
			stack.popTop();
		CHECK(stack.popTop() == nullptr);
		CHECK(stack.getOverlayCount() == 0);
	}
}
