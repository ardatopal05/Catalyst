#pragma once
// OpenGL backend'inin iç nesneleri. Yalnızca RHI/OpenGL altındaki dosyalar include eder.
#include "RHI/RHIResources.h"

#include <glad/glad.h>
#include <vector>

namespace Catalyst::RHI {
	class GLBackend;

	struct GLBuffer final : NativeBuffer {
		GLuint id = 0;
		~GLBuffer() override { if (id) glDeleteBuffers(1, &id); }
	};

	struct GLFormatInfo {
		GLenum internalFormat = 0;
		GLenum format = 0;	// yükleme verisinin bileşenleri
		GLenum type = 0;	// yükleme verisinin bileşen tipi
	};

	// Yıkılırken backend'e haber verir: FBO önbelleği ve texture birimi önbelleği silinen id'yi tutmasın
	// (GL silinen id'yi yeni bir texture'a verebilir).
	struct GLTexture final : NativeTexture {
		GLBackend* backend = nullptr;
		GLuint id = 0;
		GLFormatInfo format;
		~GLTexture() override;
	};

	struct GLSampler final : NativeSampler {
		GLBackend* backend = nullptr;
		GLuint id = 0;
		~GLSampler() override;
	};

	struct GLShader final : NativeShader {
		GLuint vertex = 0;
		GLuint fragment = 0;
		std::vector<GLSLSamplerBinding> samplers;	// birleşik sampler'lar: hangi birime hangi sampler
		~GLShader() override {
			if (vertex) glDeleteShader(vertex);
			if (fragment) glDeleteShader(fragment);
		}
	};

	// GL'de PSO yok: program + vertex formatı (VAO) + çizimde uygulanan durum bloğu.
	struct GLPipeline final : NativePipeline {
		GLuint program = 0;
		GLuint vao = 0;
		GLenum topology = GL_TRIANGLES;
		std::vector<GLsizei> strides;	// vertex buffer slot'u başına
		std::vector<GLSLSamplerBinding> samplers;
		RasterizerState rasterizer;
		DepthStencilState depthStencil;
		BlendState blend;
		~GLPipeline() override {
			if (program) glDeleteProgram(program);
			if (vao) glDeleteVertexArrays(1, &vao);
		}
	};

	// GL'de descriptor set karşılığı yok; bağlama çizim sırasında binding noktalarıyla yapılır.
	struct GLResourceSet final : NativeResourceSet {};
}
