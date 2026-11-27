#include "Platform/OpenGL/OpenGL_Context.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

using namespace Catalyst;

namespace {
#ifndef CATALYST_DIST
	const char* debugSourceName(GLenum source) {
		switch (source) {
		case GL_DEBUG_SOURCE_API:             return "API";
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   return "WindowSystem";
		case GL_DEBUG_SOURCE_SHADER_COMPILER: return "ShaderCompiler";
		case GL_DEBUG_SOURCE_THIRD_PARTY:     return "ThirdParty";
		case GL_DEBUG_SOURCE_APPLICATION:     return "Application";
		default:                              return "Other";
		}
	}

	void APIENTRY onGLDebugMessage(GLenum source, GLenum /*type*/, GLuint id, GLenum severity,
		GLsizei /*length*/, const GLchar* message, const void* /*userParam*/) {
		switch (severity) {
		case GL_DEBUG_SEVERITY_HIGH:
			CATALYST_CORE_ERROR("OpenGL [{0}, id={1}]: {2}", debugSourceName(source), id, message);
			break;
		case GL_DEBUG_SEVERITY_MEDIUM:
		case GL_DEBUG_SEVERITY_LOW:
			CATALYST_CORE_WARN("OpenGL [{0}, id={1}]: {2}", debugSourceName(source), id, message);
			break;
		default:
			// GL_DEBUG_SEVERITY_NOTIFICATION: sürücünün bilgi mesajları (ör. "buffer will use VIDEO memory"); gürültü.
			break;
		}
	}
#endif
}

void OpenGL_Context::applyWindowHints() {
	glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef CATALYST_DEBUG
	glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
}

bool OpenGL_Context::attach(GLFWwindow* window) {
	CATALYST_PROFILE_FUNCTION();
	m_window = window;
	glfwMakeContextCurrent(window);

	if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
		CATALYST_CORE_CRITICAL("Failed to initialize GLAD");
		return false;
	}
	CATALYST_CORE_INFO("OpenGL {0} | {1} | {2}",
		reinterpret_cast<const char*>(glGetString(GL_VERSION)),
		reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
		reinterpret_cast<const char*>(glGetString(GL_VENDOR)));

#ifndef CATALYST_DIST
	// GL hataları ve uyarıları log'a düşer (roadmap 2.8). Debug'da senkron: hata, onu üreten çağrının
	// call stack'inde raporlanır (breakpoint koymak kolay).
	glEnable(GL_DEBUG_OUTPUT);
	#ifdef CATALYST_DEBUG
	glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
	#endif
	glDebugMessageCallback(onGLDebugMessage, nullptr);
#endif
	return true;
}

void OpenGL_Context::setVSync(bool enabled) {
	glfwSwapInterval(enabled ? 1 : 0);
}

void OpenGL_Context::swapBuffers() {
	CATALYST_PROFILE_FUNCTION();
	glfwSwapBuffers(m_window);
}
