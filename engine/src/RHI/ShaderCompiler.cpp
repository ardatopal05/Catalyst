#include "RHI/ShaderCompiler.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wrl/client.h>
#include <dxc/dxcapi.h>

#include <spirv_cross/spirv_glsl.hpp>

#include <cstring>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>

using namespace Catalyst;
using namespace Catalyst::RHI;
using Microsoft::WRL::ComPtr;

namespace {
	// Derleyici ya da ayarlar değişince önbellek geçersiz olsun diye anahtara katılır.
	constexpr std::string_view CacheVersionTag = "dxc-1.9.2609|spirv-cross-vulkan-sdk-1.4.363.0|catalyst-1";

	uint64_t fnv1a(std::string_view data, uint64_t hash = 14695981039346656037ull) {
		for (unsigned char c : data) {
			hash ^= c;
			hash *= 1099511628211ull;
		}
		return hash;
	}

	std::wstring widen(std::string_view text) {
		if (text.empty())
			return {};
		const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
		std::wstring result(static_cast<size_t>(length), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
		return result;
	}

	std::optional<std::string> readTextFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return std::nullopt;
		std::stringstream buffer;
		buffer << file.rdbuf();
		return buffer.str();
	}

	std::optional<std::vector<uint32_t>> readSpirvFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		if (!file)
			return std::nullopt;
		const auto size = static_cast<size_t>(file.tellg());
		if (size == 0 || size % 4 != 0)
			return std::nullopt;
		std::vector<uint32_t> words(size / 4);
		file.seekg(0);
		file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(size));
		return file ? std::optional(std::move(words)) : std::nullopt;
	}

	void writeSpirvFile(const std::filesystem::path& path, const std::vector<uint32_t>& words) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char*>(words.data()), static_cast<std::streamsize>(words.size() * sizeof(uint32_t)));
	}

	const char* stageProfile(ShaderStage stage) {
		switch (stage) {
		case ShaderStage::Vertex:   return "vs_6_0";
		case ShaderStage::Fragment: return "ps_6_0";
		default:                    return "";
		}
	}

	void mergeUniformBuffer(ShaderReflection& reflection, UniformBufferReflection ubo) {
		for (auto& existing : reflection.uniformBuffers) {
			if (existing.set == ubo.set && existing.binding == ubo.binding) {
				existing.stages = static_cast<ShaderStage>(static_cast<uint32_t>(existing.stages) | static_cast<uint32_t>(ubo.stages));
				existing.size = std::max(existing.size, ubo.size);
				return;
			}
		}
		reflection.uniformBuffers.push_back(std::move(ubo));
	}
}

struct ShaderCompiler::Impl {
	HMODULE module = nullptr;
	ComPtr<IDxcUtils> utils;
	ComPtr<IDxcCompiler3> compiler;
	ComPtr<IDxcIncludeHandler> includeHandler;

	Impl() {
		module = LoadLibraryW(L"dxcompiler.dll");
		if (!module) {
			CATALYST_CORE_ERROR("ShaderCompiler: dxcompiler.dll yüklenemedi (exe'nin yanında olmalı; bkz. third_party/bin).");
			return;
		}
		auto createInstance = reinterpret_cast<DxcCreateInstanceProc>(reinterpret_cast<void*>(GetProcAddress(module, "DxcCreateInstance")));
		if (!createInstance
			|| FAILED(createInstance(CLSID_DxcUtils, IID_PPV_ARGS(&utils)))
			|| FAILED(createInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)))
			|| FAILED(utils->CreateDefaultIncludeHandler(&includeHandler))) {
			CATALYST_CORE_ERROR("ShaderCompiler: DXC başlatılamadı.");
			includeHandler.Reset();
			compiler.Reset();
			utils.Reset();
		}
	}

	~Impl() {
		includeHandler.Reset();
		compiler.Reset();
		utils.Reset();
		if (module)
			FreeLibrary(module);
	}

	bool isAvailable() const { return compiler != nullptr; }

	// HLSL -> SPIR-V. Başarısızsa errors doldurulur.
	std::optional<std::vector<uint32_t>> compileToSpirv(const std::string& source, const std::filesystem::path& sourcePath,
		const std::string& entryPoint, ShaderStage stage, std::string& errors) {
		CATALYST_PROFILE_SCOPE("DXC::Compile");
		const std::wstring path = sourcePath.wstring();
		const std::wstring entry = widen(entryPoint);
		const std::wstring profile = widen(stageProfile(stage));
		const std::wstring includeDir = sourcePath.parent_path().wstring();

		std::vector<LPCWSTR> arguments = {
			path.c_str(),
			L"-E", entry.c_str(),
			L"-T", profile.c_str(),
			L"-HV", L"2021",
			L"-spirv",
			L"-fspv-target-env=vulkan1.3",
			L"-fvk-use-dx-layout",		// cbuffer düzeni D3D12 ile aynı: C++ struct'ları her backend'de aynı
			L"-I", includeDir.c_str(),
#ifdef CATALYST_DEBUG
			L"-Od",
#endif
		};

		const DxcBuffer buffer{ source.data(), source.size(), DXC_CP_UTF8 };
		ComPtr<IDxcResult> result;
		HRESULT hr = compiler->Compile(&buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includeHandler.Get(), IID_PPV_ARGS(&result));

		HRESULT status = E_FAIL;
		if (SUCCEEDED(hr))
			result->GetStatus(&status);

		ComPtr<IDxcBlobUtf8> messages;
		if (result)
			result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&messages), nullptr);
		const std::string messageText = (messages && messages->GetStringLength() > 0)
			? std::string(messages->GetStringPointer(), messages->GetStringLength()) : std::string();

		if (FAILED(hr) || FAILED(status)) {
			errors += messageText.empty() ? std::format("DXC derleme hatası (hr=0x{:08X})\n", static_cast<uint32_t>(FAILED(hr) ? hr : status)) : messageText;
			return std::nullopt;
		}
		if (!messageText.empty())
			CATALYST_CORE_WARN("Shader uyarısı ({0}, {1}):\n{2}", sourcePath.filename().string(), entryPoint, messageText);

		ComPtr<IDxcBlob> object;
		result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
		if (!object || object->GetBufferSize() % 4 != 0) {
			errors += "DXC geçersiz SPIR-V üretti.\n";
			return std::nullopt;
		}
		std::vector<uint32_t> spirv(object->GetBufferSize() / 4);
		std::memcpy(spirv.data(), object->GetBufferPointer(), object->GetBufferSize());
		return spirv;
	}
};

ShaderCompiler::ShaderCompiler() : m_impl(std::make_unique<Impl>()) {}
ShaderCompiler::~ShaderCompiler() = default;

bool ShaderCompiler::isAvailable() const {
	return m_impl->isAvailable();
}

ShaderCompileResult ShaderCompiler::compile(const std::filesystem::path& sourcePath, const ShaderDesc& desc, ShaderTarget target) {
	CATALYST_PROFILE_FUNCTION();
	ShaderCompileResult result;

	if (!isAvailable()) {
		result.errors = "Shader derleyicisi (DXC) kullanılamıyor.";
		return result;
	}
	if (target == ShaderTarget::DXIL) {
		result.errors = "DXIL hedefi Faz 11'de eklenecek.";
		return result;
	}

	const std::optional<std::string> source = readTextFile(sourcePath);
	if (!source) {
		result.errors = std::format("Shader dosyası açılamadı: {}", sourcePath.string());
		return result;
	}

	const std::pair<ShaderStage, const std::string*> stages[] = {
		{ ShaderStage::Vertex, &desc.vertexEntry },
		{ ShaderStage::Fragment, &desc.fragmentEntry },
	};

	for (const auto& [stage, entryPoint] : stages) {
		CompiledShaderStage compiled;
		compiled.stage = stage;
		compiled.entryPoint = *entryPoint;

		// 1) HLSL -> SPIR-V (önbellekten ya da DXC ile)
		std::filesystem::path cacheFile;
		if (!m_cacheDirectory.empty()) {
			uint64_t key = fnv1a(*source);
			key = fnv1a(*entryPoint, key);
			key = fnv1a(stageProfile(stage), key);
#ifdef CATALYST_DEBUG
			key = fnv1a("debug", key);
#endif
			key = fnv1a(CacheVersionTag, key);
			cacheFile = m_cacheDirectory / std::format("{:016x}.spv", key);
		}

		std::optional<std::vector<uint32_t>> spirv;
		if (!cacheFile.empty())
			spirv = readSpirvFile(cacheFile);
		if (spirv) {
			++result.stagesFromCache;
		}
		else {
			spirv = m_impl->compileToSpirv(*source, sourcePath, *entryPoint, stage, result.errors);
			if (!spirv)
				return result;
			if (!cacheFile.empty())
				writeSpirvFile(cacheFile, *spirv);
		}

		// 2) Reflection ve (GL için) SPIR-V -> GLSL
		try {
			spirv_cross::CompilerGLSL glsl(*spirv);
			// Yalnızca bu aşamada gerçekten kullanılan kaynaklar: hangi kaynağın hangi aşamaya görünür olacağını
			// (Vulkan descriptor stage flag'leri) doğru belirler; GLSL çıktısına da kullanılmayanlar yazılmaz.
			auto activeVariables = glsl.get_active_interface_variables();
			const spirv_cross::ShaderResources resources = glsl.get_shader_resources(activeVariables);
			glsl.set_enabled_interface_variables(std::move(activeVariables));

			for (const auto& ubo : resources.uniform_buffers) {
				const uint32_t set = glsl.get_decoration(ubo.id, spv::DecorationDescriptorSet);
				const uint32_t binding = glsl.get_decoration(ubo.id, spv::DecorationBinding);
				if (set >= GLSLBindings::MaxSets || binding >= GLSLBindings::MaxBindingsPerSet) {
					result.errors += std::format("'{}': uniform buffer set/binding sınırların dışında (space{}, b{}; en fazla space{}, b{}).\n",
						ubo.name, set, binding, GLSLBindings::MaxSets - 1, GLSLBindings::MaxBindingsPerSet - 1);
					return result;
				}
				// HLSL'deki isim: değişkenin adı ("Camera"); yoksa blok tipinin adı ("type.Camera").
				const std::string& variableName = glsl.get_name(ubo.id);
				mergeUniformBuffer(result.shader.reflection, {
					variableName.empty() ? ubo.name : variableName, set, binding,
					static_cast<uint32_t>(glsl.get_declared_struct_size(glsl.get_type(ubo.base_type_id))), stage });

				if (target == ShaderTarget::GLSL) {
					glsl.unset_decoration(ubo.id, spv::DecorationDescriptorSet);
					glsl.set_decoration(ubo.id, spv::DecorationBinding, GLSLBindings::uniformBuffer(set, binding));
				}
			}

			for (const auto& pushConstants : resources.push_constant_buffers) {
				const auto size = static_cast<uint32_t>(glsl.get_declared_struct_size(glsl.get_type(pushConstants.base_type_id)));
				if (size > MaxPushConstantSize) {
					result.errors += std::format("Push constant bloğu {} bayt; en fazla {} bayt olabilir.\n", size, MaxPushConstantSize);
					return result;
				}
				result.shader.reflection.pushConstantSize = std::max(result.shader.reflection.pushConstantSize, size);
				if (target == ShaderTarget::GLSL)
					glsl.set_decoration(pushConstants.id, spv::DecorationBinding, GLSLBindings::PushConstants);
			}

			if (stage == ShaderStage::Vertex) {
				// DXC girdileri "in.var.<SEMANTİK>" olarak adlandırır; semantiği (POSITION, TEXCOORD0) VertexLayout eleman
				// adlarıyla karşılaştırılabilsin diye ayıkla.
				constexpr std::string_view inputPrefix = "in.var.";
				for (const auto& input : resources.stage_inputs) {
					std::string name = input.name;
					if (std::string_view(name).starts_with(inputPrefix))
						name.erase(0, inputPrefix.size());
					result.shader.reflection.vertexInputs.push_back({ std::move(name), glsl.get_decoration(input.id, spv::DecorationLocation) });
				}
				std::sort(result.shader.reflection.vertexInputs.begin(), result.shader.reflection.vertexInputs.end(),
					[](const auto& a, const auto& b) { return a.location < b.location; });
			}

			if (target == ShaderTarget::GLSL) {
				spirv_cross::CompilerGLSL::Options options = glsl.get_common_options();
				options.version = 460;
				options.es = false;
				options.vulkan_semantics = false;
				options.emit_push_constant_as_uniform_buffer = true;
				glsl.set_common_options(options);
				compiled.glsl = glsl.compile();
			}
		}
		catch (const std::exception& e) {
			result.errors += std::format("SPIRV-Cross hatası ({}, {}): {}\n", sourcePath.filename().string(), *entryPoint, e.what());
			return result;
		}

		compiled.spirv = std::move(*spirv);
		result.shader.stages.push_back(std::move(compiled));
	}

	result.success = true;
	return result;
}
