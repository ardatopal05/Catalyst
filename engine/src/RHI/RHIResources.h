#pragma once
// RHI'nin iç detayı: kaynak kayıtları ve backend nesnelerinin taban sınıfları.
// Yalnızca RHIDevice.cpp ve backend'ler include eder; kullanıcı kodu görmez.
#include "RHI/RHITypes.h"
#include "RHI/ShaderCompiler.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Catalyst::RHI {

	// Backend'e özel (API'ye ait) nesnelerin ortak tabanı. Cihaz yeniden oluşturulurken hepsi yıkılır.
	struct NativeObject {
		virtual ~NativeObject() = default;
	};
	struct NativeBuffer : NativeObject {};
	struct NativeTexture : NativeObject {};
	struct NativeSampler : NativeObject {};
	struct NativeShader : NativeObject {};
	struct NativePipeline : NativeObject {};
	struct NativeComputePipeline : NativeObject {};
	struct NativeResourceSet : NativeObject {};

	// Kayıtlar API'den bağımsızdır ve cihaz yeniden oluşturulsa da yaşar; handle'lar bunlara işaret eder.
	// `native`, kaydın o anki backend'deki karşılığıdır (yeniden oluşturulabilir, oluşturulamadıysa nullptr).

	struct Buffer {
		BufferDesc desc;
		std::vector<std::byte> retainedData;	// RecreatePolicy::RetainInitialData ise
		std::unique_ptr<NativeBuffer> native;
	};

	struct Texture {
		TextureDesc desc;						// mipLevels burada çözülmüş halde (0 değil)
		std::vector<std::byte> retainedData;	// RetainInitialData ise mip 0 (sıkı paketlenmiş satırlar)
		std::unique_ptr<NativeTexture> native;
	};

	struct Sampler {
		SamplerDesc desc;
		std::unique_ptr<NativeSampler> native;
	};

	struct Shader {
		ShaderDesc desc;
		std::filesystem::path sourcePath;		// çözülmüş gerçek yol (hot reload izler)
		std::filesystem::file_time_type lastWriteTime{};
		// Son derlemede #include edilen dosyalar ve o anki değişiklik zamanları: biri değişince shader yeniden derlenir.
		std::vector<std::filesystem::path> dependencies;
		std::vector<std::filesystem::file_time_type> dependencyWriteTimes;
		ShaderReflection reflection;
		std::string lastError;					// son derleme hatası (debug UI)
		std::unique_ptr<NativeShader> native;	// derleme başarısızsa nullptr
	};

	struct GraphicsPipeline {
		GraphicsPipelineDesc desc;
		uint32_t pushConstantSize = 0;			// shader reflection'dan
		std::unique_ptr<NativePipeline> native;	// shader'ı yoksa ya da oluşturulamadıysa nullptr
	};

	struct ComputePipeline {
		ComputePipelineDesc desc;
		uint32_t pushConstantSize = 0;
		std::unique_ptr<NativeComputePipeline> native;	// shader'ı yoksa ya da oluşturulamadıysa nullptr
	};

	struct ResourceSet {
		ResourceSetDesc desc;
		std::unique_ptr<NativeResourceSet> native;	// OpenGL'de gerekmez (nullptr olabilir)
	};
}
