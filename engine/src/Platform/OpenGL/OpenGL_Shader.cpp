#include "OpenGL_Shader.h"
#include "../../Core/Log/EngineLog.h"
#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <sstream>

using namespace Catalyst;

std::string OpenGL_Shader::readFile(const std::string& path) {
	std::ifstream file(path);
	if (!file) {
		CATALYST_CORE_ERROR("Shader file could not be opened: {0}", path);
		return "";
	}
	std::stringstream buffer;
	buffer << file.rdbuf();
	return buffer.str();
}

uint32_t OpenGL_Shader::compileStage(unsigned int glStage, const std::string& source) {
	uint32_t shader = glCreateShader(glStage);
	const char* src = source.c_str();
	glShaderSource(shader, 1, &src, nullptr);
	glCompileShader(shader);

	int success;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
	if (!success) {
		char infoLog[512];
		glGetShaderInfoLog(shader, 512, nullptr, infoLog);
		CATALYST_CORE_ERROR("Shader compilation error: {0}", infoLog);
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

uint32_t OpenGL_Shader::compileAndLink(const std::string& vertexSrc, const std::string& fragmentSrc) {
	uint32_t vertexShader = compileStage(GL_VERTEX_SHADER, vertexSrc);
	uint32_t fragmentShader = compileStage(GL_FRAGMENT_SHADER, fragmentSrc);

	if (vertexShader == 0 || fragmentShader == 0) {
		if (vertexShader) glDeleteShader(vertexShader);
		if (fragmentShader) glDeleteShader(fragmentShader);
		return 0;
	}

	uint32_t program = glCreateProgram();
	glAttachShader(program, vertexShader);
	glAttachShader(program, fragmentShader);
	glLinkProgram(program);

	int linked;
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	glDeleteShader(vertexShader);
	glDeleteShader(fragmentShader);

	if (!linked) {
		char infoLog[512];
		glGetProgramInfoLog(program, 512, nullptr, infoLog);
		CATALYST_CORE_ERROR("Shader linking error: {0}", infoLog);
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

OpenGL_Shader::OpenGL_Shader(const std::string& vertexPath, const std::string& fragmentPath, SourceType type) : m_vertexPath(vertexPath), m_fragmentPath(fragmentPath) {
	if (type == SourceType::FilePath) {
		m_hotReloadEnabled = true;
		m_vertexPath = vertexPath;
		m_fragmentPath = fragmentPath;
		m_rendererID = compileAndLink(readFile(vertexPath), readFile(fragmentPath));
		m_lastVertexWrite = std::filesystem::last_write_time(vertexPath);
		m_lastFragmentWrite = std::filesystem::last_write_time(fragmentPath);
	}
	else {
		m_hotReloadEnabled = false;
		m_rendererID = compileAndLink(vertexPath, fragmentPath);
	}
	if (m_rendererID == 0)
		CATALYST_CORE_CRITICAL("Shader failed at first compilation!");
}

OpenGL_Shader::~OpenGL_Shader() { glDeleteProgram(m_rendererID); }

void OpenGL_Shader::checkForReload() {
	auto vertexWrite = std::filesystem::last_write_time(m_vertexPath);
	auto fragmentWrite = std::filesystem::last_write_time(m_fragmentPath);

	if (vertexWrite == m_lastVertexWrite && fragmentWrite == m_lastFragmentWrite)
		return;

	CATALYST_CORE_INFO("");
	uint32_t newProgram = compileAndLink(readFile(m_vertexPath), readFile(m_fragmentPath));
	m_lastVertexWrite = vertexWrite;
	m_lastFragmentWrite = fragmentWrite;

	if (newProgram == 0) {
		CATALYST_CORE_ERROR("Shader re-compile failed."); return;
	}

	glDeleteProgram(m_rendererID);
	m_rendererID = newProgram;
	m_uniformLocationCache.clear();
	CATALYST_CORE_INFO("Shader reloaded successfully.");
}

void OpenGL_Shader::bind() {
	if (m_hotReloadEnabled) checkForReload();
	glUseProgram(m_rendererID);
}
void OpenGL_Shader::unbind() const { glUseProgram(0); }

int OpenGL_Shader::getUniformLocation(const std::string& name) {
	auto it = m_uniformLocationCache.find(name);
	if (it != m_uniformLocationCache.end()) return it->second;
	int location = glGetUniformLocation(m_rendererID, name.c_str());
	m_uniformLocationCache[name] = location;
	return location;
}

void OpenGL_Shader::setInt(const std::string& name, int value) { glUniform1i(getUniformLocation(name), value); }
void OpenGL_Shader::setFloat(const std::string& name, float value) { glUniform1f(getUniformLocation(name), value); }
void OpenGL_Shader::setFloat2(const std::string& name, const glm::vec2& value) { glUniform2fv(getUniformLocation(name), 1, glm::value_ptr(value)); }
void OpenGL_Shader::setFloat3(const std::string& name, const glm::vec3& value) { glUniform3fv(getUniformLocation(name), 1, glm::value_ptr(value)); }
void OpenGL_Shader::setFloat4(const std::string& name, const glm::vec4& value) { glUniform4fv(getUniformLocation(name), 1, glm::value_ptr(value)); }
void OpenGL_Shader::setMat3(const std::string& name, const glm::mat3& value) { glUniformMatrix3fv(getUniformLocation(name), 1, GL_FALSE, glm::value_ptr(value)); }
void OpenGL_Shader::setMat4(const std::string& name, const glm::mat4& value) { glUniformMatrix4fv(getUniformLocation(name), 1, GL_FALSE, glm::value_ptr(value)); }