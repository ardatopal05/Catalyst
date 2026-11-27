#pragma once
// RHI'nin iç detayı: kaynak kayıtları ve backend nesnelerinin taban sınıfları.
// Yalnızca RHIDevice.cpp ve backend'ler include eder; kullanıcı kodu görmez.
#include "RHI/RHITypes.h"
#include "RHI/ShaderCompiler.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <vector>

namespace Catalyst::RHI {

	// Backend'e özel (API'ye ait) nesnelerin ortak tabanı. Cihaz yeniden oluşturulurken hepsi yıkılır.
	struct NativeObject {
		virtual ~NativeObject() = default;
	};
	struct NativeBuffer : NativeObject {};
	struct NativeShader : NativeObject {};
	struct NativePipeline : NativeObject {};
	struct NativeResourceSet : NativeObject {};

	// Kayıtlar API'den bağımsızdır ve cihaz yeniden oluşturulsa da yaşar; handle'lar bunlara işaret eder.
	// `native`, kaydın o anki backend'deki karşılığıdır (yeniden oluşturulabilir, oluşturulamadıysa nullptr).

	struct Buffer {
		BufferDesc desc;
		std::vector<std::byte> retainedData;	// RecreatePolicy::RetainInitialData ise
		std::unique_ptr<NativeBuffer> native;
	};

	struct Shader {
		ShaderDesc desc;
		std::filesystem::path sourcePath;		// çözülmüş gerçek yol (hot reload izler)
		std::filesystem::file_time_type lastWriteTime{};
		ShaderReflection reflection;
		std::unique_ptr<NativeShader> native;	// derleme başarısızsa nullptr
	};

	struct GraphicsPipeline {
		GraphicsPipelineDesc desc;
		uint32_t pushConstantSize = 0;			// shader reflection'dan
		std::unique_ptr<NativePipeline> native;	// shader'ı yoksa ya da oluşturulamadıysa nullptr
	};

	struct ResourceSet {
		ResourceSetDesc desc;
		std::unique_ptr<NativeResourceSet> native;	// OpenGL'de gerekmez (nullptr olabilir)
	};
}
