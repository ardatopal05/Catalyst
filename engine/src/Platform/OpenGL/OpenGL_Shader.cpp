#include "Platform/OpenGL/OpenGL_Shader.h"
#include "Core/Log/EngineLog.h"
#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <sstream>
#include <system_error>

using namespace Catalyst;

namespace {
	// Dosya o an yoksa (ör. editör kaydederken dosyayı silip yeniden yazıyorsa) exception fırlatmak yerine
	// file_time_type::min() döner. Hot reload döngüsü bu sayede çökmez.
	std::filesystem::file_time_type lastWriteTimeOrMin(const std::string& path) {
		std::error_code ec;
		auto time = std::filesystem::last_write_time(path, ec);
		return ec ? std::filesystem::file_time_type::min() : time;
	}
}

std::string OpenGL_Shader::readFile(const std::string& path) {
	std::ifstream file(path);
	if (!file) {
		CATALYST_CORE_ERROR("Shader file could not be opened: {0}", path);
		return "";
	}
	std::stringstream buffer;
	buffer << file.rdbuf();
	std::string source = buffer.str();

	// UTF-8 BOM'unu at: GLSL'de "#version" dosyanın ilk token'ı olmalı, bazı sürücüler BOM'u reddeder.
	constexpr std::string_view utf8Bom = "\xEF\xBB\xBF";
	if (source.starts_with(utf8Bom))
		source.erase(0, utf8Bom.size());
	return source;
}

uint32_t OpenGL_Shader::compileStage(unsigned int glStage, const std::string& source, const std::string& debugName) {
	uint32_t shader = glCreateShader(glStage);
	const char* src = source.c_str();
	glShaderSource(shader, 1, &src, nullptr);
	glCompileShader(shader);

	int success = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
	if (!success) {
		int logLength = 0;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
		std::string infoLog(logLength > 0 ? logLength : 1, '\0');
		glGetShaderInfoLog(shader, static_cast<int>(infoLog.size()), nullptr, infoLog.data());
		CATALYST_CORE_ERROR("Shader compilation error ({0}):\n{1}", debugName, infoLog.c_str());
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

uint32_t OpenGL_Shader::compileAndLink(const std::string& vertexSrc, const std::string& fragmentSrc) {
	uint32_t vertexShader = compileStage(GL_VERTEX_SHADER, vertexSrc, m_vertexPath);
	uint32_t fragmentShader = compileStage(GL_FRAGMENT_SHADER, fragmentSrc, m_fragmentPath);

	if (vertexShader == 0 || fragmentShader == 0) {
		if (vertexShader) glDeleteShader(vertexShader);
		if (fragmentShader) glDeleteShader(fragmentShader);
		return 0;
	}

	uint32_t program = glCreateProgram();
	glAttachShader(program, vertexShader);
	glAttachShader(program, fragmentShader);
	glLinkProgram(program);

	int linked = 0;
	glGetProgramiv(program, GL_LINK_STATUS, &linked);
	glDetachShader(program, vertexShader);
	glDetachShader(program, fragmentShader);
	glDeleteShader(vertexShader);
	glDeleteShader(fragmentShader);

	if (!linked) {
		int logLength = 0;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
		std::string infoLog(logLength > 0 ? logLength : 1, '\0');
		glGetProgramInfoLog(program, static_cast<int>(infoLog.size()), nullptr, infoLog.data());
		CATALYST_CORE_ERROR("Shader linking error ({0} + {1}):\n{2}", m_vertexPath, m_fragmentPath, infoLog.c_str());
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

OpenGL_Shader::OpenGL_Shader(const std::string& vertexPath, const std::string& fragmentPath, SourceType type) {
	if (type == SourceType::FilePath) {
		m_hotReloadEnabled = true;
		m_vertexPath = vertexPath;
		m_fragmentPath = fragmentPath;
		m_lastVertexWrite = lastWriteTimeOrMin(vertexPath);
		m_lastFragmentWrite = lastWriteTimeOrMin(fragmentPath);
		m_lastCheckTime = std::chrono::steady_clock::now();
		m_rendererID = compileAndLink(readFile(vertexPath), readFile(fragmentPath));
	}
	else {
		m_hotReloadEnabled = false;
		m_vertexPath = "<inline vertex>";
		m_fragmentPath = "<inline fragment>";
		m_rendererID = compileAndLink(vertexPath, fragmentPath);
	}
	// İlk derleme başarısız olsa bile nesne yaşar; hot reload dosya düzeltildiğinde yeniden dener.
	if (m_rendererID == 0)
		CATALYST_CORE_CRITICAL("Shader failed at first compilation! ({0} + {1})", m_vertexPath, m_fragmentPath);
}

OpenGL_Shader::~OpenGL_Shader() { glDeleteProgram(m_rendererID); }

void OpenGL_Shader::checkForReload() {
	auto now = std::chrono::steady_clock::now();
	if (std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastCheckTime).count() < 500) {
		return;
	}
	m_lastCheckTime = now;
	auto vertexWrite = lastWriteTimeOrMin(m_vertexPath);
	auto fragmentWrite = lastWriteTimeOrMin(m_fragmentPath);

	// Dosyalardan biri şu an erişilemiyorsa (kaydetme sırasında) bir sonraki kontrolde tekrar bak.
	if (vertexWrite == std::filesystem::file_time_type::min() || fragmentWrite == std::filesystem::file_time_type::min())
		return;
	if (vertexWrite == m_lastVertexWrite && fragmentWrite == m_lastFragmentWrite)
		return;

	CATALYST_CORE_INFO("Shader değişikliği algılandı, yeniden derleniyor: {0} + {1}", m_vertexPath, m_fragmentPath);
	uint32_t newProgram = compileAndLink(readFile(m_vertexPath), readFile(m_fragmentPath));
	m_lastVertexWrite = vertexWrite;
	m_lastFragmentWrite = fragmentWrite;

	if (newProgram == 0) {
		CATALYST_CORE_ERROR("Shader re-compile failed, önceki sürüm kullanılmaya devam ediyor."); return;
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
