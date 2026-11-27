#pragma once
#include "Renderer/Shader.h"
#include <filesystem>
#include <unordered_map>
#include <cstdint>
#include <chrono>

namespace Catalyst {
	class OpenGL_Shader : public Shader {
	public:
		enum class SourceType { FilePath, SourceCode };

		OpenGL_Shader(const std::string& vertexPath, const std::string& fragmentPath, SourceType type);
		~OpenGL_Shader() override;

		void bind() override;
		void unbind() const override;

		void setInt(const std::string& name, int value) override;
		void setFloat(const std::string& name, float value) override;
		void setFloat2(const std::string& name, const glm::vec2& value) override;
		void setFloat3(const std::string& name, const glm::vec3& value) override;
		void setFloat4(const std::string& name, const glm::vec4& value) override;
		void setMat3(const std::string& name, const glm::mat3& value) override;
		void setMat4(const std::string& name, const glm::mat4& value) override;
	private:
		uint32_t compileAndLink(const std::string& vertexSrc, const std::string& fragmentSrc);
		uint32_t compileStage(unsigned int glStage, const std::string& source, const std::string& debugName);
		void checkForReload();
		int getUniformLocation(const std::string& name);
		static std::string readFile(const std::string& path);
		unsigned int m_rendererID = 0;
		// FilePath modunda dosya yolları; SourceCode modunda yalnızca log'larda görünen bir isim.
		std::string m_vertexPath, m_fragmentPath;
		std::filesystem::file_time_type m_lastVertexWrite{};
		std::filesystem::file_time_type m_lastFragmentWrite{};
		std::unordered_map<std::string, int> m_uniformLocationCache;
		bool m_hotReloadEnabled = false;
		std::chrono::time_point<std::chrono::steady_clock> m_lastCheckTime;
	};
}
