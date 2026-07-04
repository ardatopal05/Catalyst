#pragma once
#include "../src/Core/CatalystApplication.h"

extern Catalyst::CatalystApplication* CreateApplication();

int main() {
	auto app = CreateApplication();
	app->run();
	delete app;
}