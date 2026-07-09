#pragma once
#include "../src/Core/CatalystApplication.h"
#include "Log.h"
extern Catalyst::CatalystApplication* CreateApplication();

int main() {
	Catalyst::Log::init();

	auto app = CreateApplication();
	app->run();
	delete app;
}