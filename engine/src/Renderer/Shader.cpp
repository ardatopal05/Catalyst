#include "Shader.h"
#include "Renderer.h"
#include "../Platform/OpenGL/OpenGL_Shader.h"

namespace Catalyst {
	std::unique_ptr<Shader> Shader::create(const std::string& vertexPath, const std::string& fragmentPath) {
		switch (Renderer::getAPI()) {
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_Shader>(vertexPath, fragmentPath, OpenGL_Shader::SourceType::FilePath);
		default: return nullptr; 
		}
	}

	std::unique_ptr<Shader> Shader::createDefault() {
		static const char* vertexSrc = R"(
		#version 460 core
		layout(location = 0) in vec3 a_Position;
		void main() { gl_Position = vec4(a_Position, 1.0); }
	)";
		static const char* fragmentSrc = R"(
		#version 460 core
		out vec4 o_Color;
		uniform vec4 u_Color;
		void main() { o_Color = u_Color; }
	)";
		switch (Renderer::getAPI()) {
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_Shader>(vertexSrc, fragmentSrc, OpenGL_Shader::SourceType::SourceCode);
		default: return nullptr;
		}
	}
}