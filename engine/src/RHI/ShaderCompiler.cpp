#include "RHI/ShaderCompiler.h"
#include "Core/FileSystem/PathText.h"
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
	constexpr std::string_view CacheVersionTag = "dxc-1.9.2609|spirv-cross-vulkan-sdk-1.4.363.0|catalyst-2";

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

	// SPIR-V hedef ortamı. OpenGL'e gidecek SPIR-V, Vulkan 1.2 ortamına derlenir: Vulkan 1.3'te HLSL'in discard/clip'i
	// OpDemoteToHelperInvocation olur ve SPIRV-Cross bunu GL GLSL'e çeviremez; 1.2'de OpKill olur, bu da GLSL'in
	// `discard`'ıyla aynıdır. Vulkan backend'i (Faz 4) 1.3 ile HLSL'e uygun demote semantiğini alır.
	const wchar_t* targetEnvironment(ShaderTarget target) {
		return target == ShaderTarget::GLSL ? L"-fspv-target-env=vulkan1.2" : L"-fspv-target-env=vulkan1.3";
	}

	const char* stageProfile(ShaderStage stage) {
		switch (stage) {
		case ShaderStage::Vertex:   return "vs_6_0";
		case ShaderStage::Fragment: return "ps_6_0";
		default:                    return "";
		}
	}

	void mergeResource(std::vector<ResourceReflection>& resources, ResourceReflection resource) {
		for (auto& existing : resources) {
			if (existing.set == resource.set && existing.binding == resource.binding) {
				existing.stages = existing.stages | resource.stages;
				return;
			}
		}
		resources.push_back(std::move(resource));
	}

	// Aynı birim iki aşamada da kullanılabilir; ama farklı sampler'larla kullanılamaz (GL kısıtı).
	bool mergeGLSLSampler(std::vector<GLSLSamplerBinding>& bindings, const GLSLSamplerBinding& binding) {
		for (const auto& existing : bindings) {
			if (existing.textureUnit != binding.textureUnit)
				continue;
			if (existing.hasSampler == binding.hasSampler && existing.samplerSet == binding.samplerSet && existing.samplerBinding == binding.samplerBinding)
				return true;
			if (!existing.hasSampler || !binding.hasSampler)
				return true;	// biri sampler'sız (Load) okuyor: sampler'lı olan geçerli
			return false;
		}
		bindings.push_back(binding);
		return true;
	}

	ShaderValueType classifyMember(const spirv_cross::SPIRType& type) {
		if (!type.array.empty() || type.basetype == spirv_cross::SPIRType::Struct)
			return ShaderValueType::Unknown;
		if (type.columns == 4 && type.vecsize == 4 && type.basetype == spirv_cross::SPIRType::Float)
			return ShaderValueType::Float4x4;
		if (type.columns != 1 || type.vecsize < 1 || type.vecsize > 4)
			return ShaderValueType::Unknown;
		const uint32_t component = type.vecsize - 1;
		switch (type.basetype) {
		case spirv_cross::SPIRType::Float: return static_cast<ShaderValueType>(static_cast<uint32_t>(ShaderValueType::Float) + component);
		case spirv_cross::SPIRType::Int: return static_cast<ShaderValueType>(static_cast<uint32_t>(ShaderValueType::Int) + component);
		case spirv_cross::SPIRType::UInt: return static_cast<ShaderValueType>(static_cast<uint32_t>(ShaderValueType::UInt) + component);
		default: return ShaderValueType::Unknown;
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
		const std::string& entryPoint, ShaderStage stage, ShaderTarget target, std::string& errors) {
		CATALYST_PROFILE_SCOPE("DXC::Compile");
		const std::wstring path = sourcePath.wstring();
		const std::wstring entry = widen(entryPoint);
		const std::wstring profile = widen(stageProfile(stage));
		const std::wstring includeDir = sourcePath.parent_path().wstring();
		const std::wstring textureShift = std::to_wstring(SpirvBindingShift::Texture);
		const std::wstring samplerShift = std::to_wstring(SpirvBindingShift::Sampler);

		std::vector<LPCWSTR> arguments = {
			path.c_str(),
			L"-E", entry.c_str(),
			L"-T", profile.c_str(),
			L"-HV", L"2021",
			L"-spirv",
			targetEnvironment(target),
			L"-fvk-use-dx-layout",		// cbuffer düzeni D3D12 ile aynı: C++ struct'ları her backend'de aynı
			// b/t/s register'ları SPIR-V'de aynı set içinde çakışmasın (bkz. SpirvBindingShift)
			L"-fvk-t-shift", textureShift.c_str(), L"all",
			L"-fvk-s-shift", samplerShift.c_str(), L"all",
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
			CATALYST_CORE_WARN("Shader uyarısı ({0}, {1}):\n{2}", PathText::toUtf8(sourcePath.filename()), entryPoint, messageText);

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
		result.errors = "DXIL hedefi desteklenmiyor.";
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
			key = fnv1a(target == ShaderTarget::GLSL ? "env-vulkan1.2" : "env-vulkan1.3", key);
			cacheFile = m_cacheDirectory / std::format("{:016x}.spv", key);
		}

		std::optional<std::vector<uint32_t>> spirv;
		if (!cacheFile.empty())
			spirv = readSpirvFile(cacheFile);
		if (spirv) {
			++result.stagesFromCache;
		}
		else {
			spirv = m_impl->compileToSpirv(*source, sourcePath, *entryPoint, stage, target, result.errors);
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

			// SPIR-V (set, binding) -> HLSL (space, register). Sınır dışındaysa hata yazar ve false döner.
			const auto resolveRegister = [&](const spirv_cross::Resource& resource, uint32_t shift, uint32_t limit, char registerType,
				uint32_t& set, uint32_t& reg) {
				set = glsl.get_decoration(resource.id, spv::DecorationDescriptorSet);
				const uint32_t binding = glsl.get_decoration(resource.id, spv::DecorationBinding);
				reg = binding - shift;
				if (set >= MaxResourceSets || binding < shift || reg >= limit) {
					result.errors += std::format("'{}': register sınırların dışında (space{}, {}{}; en fazla space{}, {}{}).\n",
						glsl.get_name(resource.id), set, registerType, binding < shift ? binding : reg, MaxResourceSets - 1, registerType, limit - 1);
					return false;
				}
				return true;
			};
			// HLSL'deki isim: değişkenin adı ("Camera"); yoksa blok tipinin adı ("type.Camera").
			const auto hlslName = [&](const spirv_cross::Resource& resource) {
				const std::string& variableName = glsl.get_name(resource.id);
				return variableName.empty() ? resource.name : variableName;
			};

			for (const auto& ubo : resources.uniform_buffers) {
				uint32_t set = 0, binding = 0;
				if (!resolveRegister(ubo, SpirvBindingShift::UniformBuffer, MaxUniformBuffersPerSet, 'b', set, binding))
					return result;
				const spirv_cross::SPIRType& blockType = glsl.get_type(ubo.base_type_id);
				UniformBufferReflection reflected{ hlslName(ubo), set, binding, static_cast<uint32_t>(glsl.get_declared_struct_size(blockType)), stage, {} };
				for (uint32_t member = 0; member < static_cast<uint32_t>(blockType.member_types.size()); ++member) {
					reflected.members.push_back({
						glsl.get_member_name(blockType.self, member),
						classifyMember(glsl.get_type(blockType.member_types[member])),
						glsl.type_struct_member_offset(blockType, member),
						static_cast<uint32_t>(glsl.get_declared_struct_member_size(blockType, member)),
					});
				}
				mergeUniformBuffer(result.shader.reflection, std::move(reflected));

				if (target == ShaderTarget::GLSL) {
					glsl.unset_decoration(ubo.id, spv::DecorationDescriptorSet);
					glsl.set_decoration(ubo.id, spv::DecorationBinding, GLSLBindings::uniformBuffer(set, binding));
				}
			}

			for (const auto& image : resources.separate_images) {
				uint32_t set = 0, binding = 0;
				if (!resolveRegister(image, SpirvBindingShift::Texture, MaxTexturesPerSet, 't', set, binding))
					return result;
				mergeResource(result.shader.reflection.textures, { hlslName(image), set, binding, stage });
			}
			for (const auto& sampler : resources.separate_samplers) {
				uint32_t set = 0, binding = 0;
				if (!resolveRegister(sampler, SpirvBindingShift::Sampler, MaxSamplersPerSet, 's', set, binding))
					return result;
				mergeResource(result.shader.reflection.samplers, { hlslName(sampler), set, binding, stage });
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
				// GLSL'de ayrı texture/sampler yok: kullanılan her (texture, sampler) çifti birleşik bir sampler2D olur
				// ve texture'ın birimine bağlanır. Sampler'sız okunan texture'lar (Load) için sahte bir sampler kullanılır.
				const spirv_cross::VariableID dummySampler = glsl.build_dummy_sampler_for_combined_images();
				glsl.build_combined_image_samplers();
				for (const spirv_cross::CombinedImageSampler& combined : glsl.get_combined_image_samplers()) {
					const uint32_t imageSet = glsl.get_decoration(combined.image_id, spv::DecorationDescriptorSet);
					const uint32_t imageRegister = glsl.get_decoration(combined.image_id, spv::DecorationBinding) - SpirvBindingShift::Texture;
					GLSLSamplerBinding binding;
					binding.textureUnit = GLSLBindings::texture(imageSet, imageRegister);
					binding.hasSampler = combined.sampler_id != dummySampler;
					if (binding.hasSampler) {
						binding.samplerSet = glsl.get_decoration(combined.sampler_id, spv::DecorationDescriptorSet);
						binding.samplerBinding = glsl.get_decoration(combined.sampler_id, spv::DecorationBinding) - SpirvBindingShift::Sampler;
					}
					if (!mergeGLSLSampler(result.shader.glslSamplers, binding)) {
						result.errors += std::format("'{}' texture'ı birden fazla sampler ile örnekleniyor; OpenGL backend'i bunu desteklemiyor.\n",
							glsl.get_name(combined.image_id));
						return result;
					}
					// Okunabilir GLSL ("_52" yerine "u_Texture_u_Sampler"): GL hata mesajları ve RenderDoc için.
					glsl.set_name(combined.combined_id, binding.hasSampler
						? glsl.get_name(combined.image_id) + "_" + glsl.get_name(combined.sampler_id) : glsl.get_name(combined.image_id));
					glsl.unset_decoration(combined.combined_id, spv::DecorationDescriptorSet);
					glsl.set_decoration(combined.combined_id, spv::DecorationBinding, binding.textureUnit);
				}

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
			result.errors += std::format("SPIRV-Cross hatası ({}, {}): {}\n", PathText::toUtf8(sourcePath.filename()), *entryPoint, e.what());
			if (std::string_view(e.what()).find("cannot be expressed") != std::string_view::npos)
				result.errors += "  Açıklama: bir cbuffer üyesi OpenGL'in (std140) hizalamasına uymuyor. float2 üyeler 8, float3/float4 üyeler 16 baytın "
					"katında başlamalı: üyelerin sırasını değiştirin (ör. float3'ü bir float4'ün hemen ardına, tek float'ları sona koyun).\n";
			return result;
		}

		compiled.spirv = std::move(*spirv);
		result.shader.stages.push_back(std::move(compiled));
	}

	result.success = true;
	return result;
}
