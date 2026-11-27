#include "Platform/OpenGL/OpenGL_RendererAPI.h"
#include "Core/Log/EngineLog.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>

using namespace Catalyst;

void OpenGL_RendererAPI::api_init() {
	if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
		CATALYST_CORE_CRITICAL("Failed to initialize GLAD");
		return;
	}
	CATALYST_CORE_INFO("OpenGL {0} | {1} | {2}",
		reinterpret_cast<const char*>(glGetString(GL_VERSION)),
		reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
		reinterpret_cast<const char*>(glGetString(GL_VENDOR)));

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

void OpenGL_RendererAPI::api_drawIndexed(uint32_t indexCount) {
	glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
}
