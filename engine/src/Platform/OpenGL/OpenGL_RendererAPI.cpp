#include "src/Renderer/RendererAPI.h"
#include "glad/glad.h"
#include "GLFW/glfw3.h"
#include <iostream>
#include "../../Core/Log/EngineLog.h"

using namespace Catalyst;
void OpenGL_RendererAPI::api_init() {
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);
}

void OpenGL_RendererAPI::api_setViewport(int x, int y, int width, int height) {
	glViewport(x, y, width, height);
}

void OpenGL_RendererAPI::api_clear() {
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void OpenGL_RendererAPI::api_setClearColor(float r, float g, float b, float a) {
	glClearColor(r, g, b, a);
}

void OpenGL_RendererAPI::api_swapBuffers(void* nativeWindowHandle) {
	GLFWwindow* window = static_cast<GLFWwindow*>(nativeWindowHandle);
	glfwSwapBuffers(window);
}

void OpenGL_RendererAPI::GLADLoader() {
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
		CATALYST_CORE_CRITICAL("Failed to initialize GLAD");
		return;
	}
}

void OpenGL_RendererAPI::api_drawIndexed(uint32_t indexCount) {
	glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
}