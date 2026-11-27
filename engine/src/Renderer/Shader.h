#pragma once
#include <string>
#include <memory>
#include <glm/glm.hpp>

namespace Catalyst {
	class Shader {
	public:
		virtual ~Shader() = default;

		virtual void bind() = 0;
		virtual void unbind() const = 0;

		virtual void setInt(const std::string& name, int value) = 0;
		virtual void setFloat(const std::string& name, float value) = 0;
		virtual void setFloat2(const std::string& name, const glm::vec2& value) = 0;
		virtual void setFloat3(const std::string& name, const glm::vec3& value) = 0;
		virtual void setFloat4(const std::string& name, const glm::vec4& value) = 0;
		virtual void setMat3(const std::string& name, const glm::mat3& value) = 0;
		virtual void setMat4(const std::string& name, const glm::mat4& value) = 0;

		// Yollar sanal olabilir: "engine://shaders/Default.vert" (bkz. FileSystem). Dosyalar değişince hot reload olur.
		static std::unique_ptr<Shader> create(const std::string& vertexPath, const std::string& fragmentPath);
	};
}