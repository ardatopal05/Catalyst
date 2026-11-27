#include "Renderer/Shader.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_Shader.h"
#include "Core/EngineAssets.h"

namespace Catalyst {
	std::unique_ptr<Shader> Shader::create(const std::string& vertexPath, const std::string& fragmentPath) {
		switch (Renderer::getAPI()) {
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_Shader>(vertexPath, fragmentPath, OpenGL_Shader::SourceType::FilePath);
		default: return nullptr; 
		}
	}

	std::unique_ptr<Shader> Shader::createDefault() {
		std::filesystem::path shaderDir = getEngineAssetRoot() / "shaders";
		std::string vertexPath = (shaderDir / "Default.vert").string();
		std::string fragmentPath = (shaderDir / "Default.frag").string();

		switch (Renderer::getAPI()) {
		case Renderer::API::OpenGL: return std::make_unique<OpenGL_Shader>(vertexPath, fragmentPath, OpenGL_Shader::SourceType::FilePath);
		default: return nullptr;
		}
	}
}