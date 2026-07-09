#include "OpenGL_DebugDraw.h"
#include "../../Renderer/Buffer.h"
#include "../../Renderer/VertexArray.h"
#include <glad/glad.h>
#include <cstdio>
#include "../../Core/Log/EngineLog.h"

using namespace Catalyst;

namespace {
	std::unique_ptr<VertexArray> s_vertexArray;
	uint32_t s_shaderProgram = 0;

	uint32_t compileShader(unsigned int type, const char* source) {
		uint32_t shader = glCreateShader(type);
		glShaderSource(shader, 1, &source, nullptr);
		glCompileShader(shader);

		int success;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
		if (!success) {
			char infoLog[512];
			glGetShaderInfoLog(shader, 512, nullptr, infoLog);
			CATALYST_CORE_CRITICAL("Shader compilation error!");
			CATALYST_CORE_ERROR("Log: {0}", infoLog);
		}
		return shader;
	}

	void init() {
		float vertices[3 * 3] = {
			-0.5f, -0.5f, 0.0f,
			 0.5f, -0.5f, 0.0f,
			 0.0f,  0.5f, 0.0f
		};
		uint32_t indices[3] = { 0, 1, 2 };

		auto vertexBuffer = VertexBuffer::create(vertices, sizeof(vertices));
		vertexBuffer->setLayout({ { ShaderDataType::Float3, "a_Position" } });

		auto indexBuffer = IndexBuffer::create(indices, 3);

		s_vertexArray = VertexArray::create();
		s_vertexArray->addVertexBuffer(std::move(vertexBuffer));
		s_vertexArray->setIndexBuffer(std::move(indexBuffer));

		const char* vertexSrc = R"(
			#version 460 core
			layout(location = 0) in vec3 a_Position;
			void main() {
				gl_Position = vec4(a_Position, 1.0);
			}
		)";

		const char* fragmentSrc = R"(
			#version 460 core
			out vec4 o_Color;
			void main() {
				o_Color = vec4(0.9, 0.3, 0.2, 1.0);
			}
		)";

		uint32_t vertexShader = compileShader(GL_VERTEX_SHADER, vertexSrc);
		uint32_t fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentSrc);

		s_shaderProgram = glCreateProgram();
		glAttachShader(s_shaderProgram, vertexShader);
		glAttachShader(s_shaderProgram, fragmentShader);
		glLinkProgram(s_shaderProgram);

		int linked;
		glGetProgramiv(s_shaderProgram, GL_LINK_STATUS, &linked);
		if (!linked) {
			char infoLog[512];
			glGetProgramInfoLog(s_shaderProgram, 512, nullptr, infoLog);
			CATALYST_CORE_CRITICAL("Shader linking error!");
			CATALYST_CORE_ERROR("Log: {0}", infoLog);
		}

		glDeleteShader(vertexShader);
		glDeleteShader(fragmentShader);
	}
}

void OpenGL_DebugDraw::drawTriangle() {
	if (!s_vertexArray)
		init();

	glUseProgram(s_shaderProgram);
	s_vertexArray->bind();
	glDrawElements(GL_TRIANGLES, s_vertexArray->getIndexBuffer()->getCount(), GL_UNSIGNED_INT, nullptr);
}