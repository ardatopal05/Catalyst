#include "Renderer/Shader.h"
#include "Renderer/Renderer.h"
#include "Platform/OpenGL/OpenGL_Shader.h"
#include "Core/FileSystem/FileSystem.h"

namespace Catalyst {
	std::unique_ptr<Shader> Shader::create(const std::string& vertexPath, const std::string& fragmentPath) {
		const std::string vertexFile = FileSystem::resolve(vertexPath).string();
		const std::string fragmentFile = FileSystem::resolve(fragmentPath).string();

		switch (Renderer::getAPI()) {
		case GraphicsAPI::OpenGL: return std::make_unique<OpenGL_Shader>(vertexFile, fragmentFile, OpenGL_Shader::SourceType::FilePath);
		default: return nullptr;
		}
	}
}
