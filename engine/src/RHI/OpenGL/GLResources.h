#pragma once
// OpenGL backend'inin iç nesneleri. Yalnızca RHI/OpenGL altındaki dosyalar include eder.
#include "RHI/RHIResources.h"
#include "RHI/ShaderCompiler.h"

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

	GLenum toGLTarget(TextureDimension dimension);

	// Yıkılırken backend'e haber verir: FBO önbelleği ve texture birimi önbelleği silinen id'yi tutmasın
	// (GL silinen id'yi yeni bir texture'a verebilir).
	struct GLTexture final : NativeTexture {
		GLBackend* backend = nullptr;
		GLuint id = 0;
		GLenum target = GL_TEXTURE_2D;
		GLFormatInfo format;
		TextureDimension dimension = TextureDimension::Texture2D;
		uint32_t mipLevels = 1, layers = 1;

		// Alt aralık ya da başka şekil (glTextureView; ör. küpün 2D dizi görünümü, dizinin tek katmanı). İlk istekte
		// oluşturulur, texture yaşadıkça önbellekte kalır. Tam aralık ve aynı şekil: texture'ın kendisi.
		GLuint getView(GLenum viewTarget, uint32_t baseMip, uint32_t mipCount, uint32_t baseLayer, uint32_t layerCount) const;
		// Bir mip seviyesine bölge yükler (pixels: CPU adresi ya da bağlı GL_PIXEL_UNPACK_BUFFER'da offset). Dizilerde
		// z/depth katmanlar, 3D'de derinlik dilimleri.
		void upload(uint32_t mipLevel, const TextureRegion& region, const void* pixels) const;
		~GLTexture() override;
	private:
		struct CachedView {
			GLenum target;
			uint32_t baseMip, mipCount, baseLayer, layerCount;
			GLuint id;
		};
		mutable std::vector<CachedView> m_views;
	};

	struct GLSampler final : NativeSampler {
		GLBackend* backend = nullptr;
		GLuint id = 0;
		~GLSampler() override;
	};

	// Programın kaynak tablosu (reflection'dan): çizim/dispatch öncesinde bağlı resource set'lerden bu tabloya göre
	// bağlanır. GL'de texture'ın hedefi (2D, dizi, küp) shader'daki bildirimle aynı olmalı; gerekirse görünüm kullanılır.
	struct GLProgramResources {
		struct Texture {
			uint32_t unit = 0, set = 0, binding = 0;
			TextureDimension dimension = TextureDimension::Texture2D;
		};
		struct Storage {
			GLSLStorageBinding::Kind kind = GLSLStorageBinding::Kind::StructuredBuffer;
			uint32_t set = 0, binding = 0, glBinding = 0;
			TextureDimension dimension = TextureDimension::Texture2D;	// RWTexture
			Format format = Format::Unknown;							// RWTexture
		};
		std::vector<GLSLSamplerBinding> samplers;	// birleşik sampler'lar: hangi birime hangi sampler
		std::vector<Texture> textures;
		std::vector<Storage> storage;
	};

	struct GLShader final : NativeShader {
		GLuint vertex = 0;
		GLuint fragment = 0;
		GLuint compute = 0;
		GLProgramResources resources;
		~GLShader() override {
			if (vertex) glDeleteShader(vertex);
			if (fragment) glDeleteShader(fragment);
			if (compute) glDeleteShader(compute);
		}
	};

	// GL'de PSO yok: program + vertex formatı (VAO) + çizimde uygulanan durum bloğu.
	struct GLPipeline final : NativePipeline {
		GLuint program = 0;
		GLuint vao = 0;
		GLenum topology = GL_TRIANGLES;
		std::vector<GLsizei> strides;	// vertex buffer slot'u başına
		GLProgramResources resources;
		RasterizerState rasterizer;
		DepthStencilState depthStencil;
		BlendState blend;
		~GLPipeline() override {
			if (program) glDeleteProgram(program);
			if (vao) glDeleteVertexArrays(1, &vao);
		}
	};

	struct GLComputePipeline final : NativeComputePipeline {
		GLuint program = 0;
		GLProgramResources resources;
		~GLComputePipeline() override {
			if (program) glDeleteProgram(program);
		}
	};

	// GL'de descriptor set karşılığı yok; bağlama çizim sırasında binding noktalarıyla yapılır.
	struct GLResourceSet final : NativeResourceSet {};
}
