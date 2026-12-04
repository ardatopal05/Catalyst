#include "RhiTests.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <span>
#include <string_view>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	// 1) Buffer testi
	constexpr uint32_t BufferElements = 100;	// 64'ün katı değil: shader sınırı denetler
	constexpr uint32_t BufferAdd = 1000;
	constexpr uint32_t DefineValue = 5;		// ShaderDesc::defines ile
	constexpr uint32_t CounterStart = 7;		// fillBuffer ile
	// 2) RWTexture2D -> örnekleme
	constexpr uint32_t ImageSize = 16;
	// 3) Texture şekilleri: 16x1 hedef
	constexpr uint32_t SampleWidth = 16;
	// 4) Mip/katman hedefi: 8x8, 2 mip, 2 katman (mip 1 = 4x4)
	constexpr uint32_t RenderedSize = 8;
	// 5) Indirect
	constexpr uint32_t IndirectSize = 4;
	constexpr uint32_t IndirectThreads = 2 * 32;	// GPU'da yazılan {2, 1, 1} grup x [numthreads(32, 1, 1)]
	// 9) Hot reload
	constexpr uint32_t ReloadFirst = 111, ReloadSecond = 222;

	struct ComputeParams {
		uint32_t count = 0, add = 0, width = 0, height = 0;
	};
	struct DrawParams {
		float color[4] = {};
		float depth = 0.0f;
		float padding[3] = {};
	};
	DrawParams drawParams(float r, float g, float b, float a, float depth = 0.0f) {
		return { { r, g, b, a }, depth, {} };
	}

	using Pixel = std::array<uint8_t, 4>;
	constexpr float unorm(uint32_t value) { return static_cast<float>(value) / 255.0f; }
	ClearColor clearOf(const Pixel& pixel) { return { unorm(pixel[0]), unorm(pixel[1]), unorm(pixel[2]), unorm(pixel[3]) }; }

	// Yüklenen texture'ların renkleri (Load ve nokta örneklemesi birebir döner).
	Pixel arrayColor(uint32_t layer) { return { static_cast<uint8_t>(40 + layer * 50), 20, 200, 255 }; }
	Pixel cubeColor(uint32_t face) { return { 10, static_cast<uint8_t>(30 + face * 35), 90, 255 }; }
	Pixel volumeColor(uint32_t slice) { return { 70, 80, static_cast<uint8_t>(100 + slice * 100), 255 }; }
	constexpr Pixel RenderedLayer0 = { 255, 0, 0, 255 };
	constexpr Pixel RenderedLayer1 = { 0, 128, 255, 255 };
	constexpr Pixel RenderedDraw = { 255, 255, 0, 255 };
	constexpr Pixel IndirectColor = { 51, 102, 153, 255 };
	constexpr Pixel IndexedColor = { 255, 0, 255, 255 };

	std::vector<std::byte> pixelBytes(std::span<const Pixel> pixels) {
		std::vector<std::byte> bytes(pixels.size_bytes());
		std::memcpy(bytes.data(), pixels.data(), bytes.size());
		return bytes;
	}

	std::string pixelText(const uint8_t* pixel) {
		return std::format("({}, {}, {}, {})", pixel[0], pixel[1], pixel[2], pixel[3]);
	}

	float halfToFloat(uint16_t half) {
		const uint32_t exponent = (half >> 10) & 31u, mantissa = half & 1023u;
		const float value = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
			: std::ldexp(static_cast<float>(mantissa | 1024u), static_cast<int>(exponent) - 25);
		return (half & 0x8000u) ? -value : value;
	}

	// İşaretsiz küçük float (R11G11B10): 5 bit üs, mantissaBits bit mantis.
	float smallFloat(uint32_t bits, uint32_t mantissaBits) {
		const uint32_t mantissa = bits & ((1u << mantissaBits) - 1u);
		const uint32_t exponent = (bits >> mantissaBits) & 31u;
		const float fraction = static_cast<float>(mantissa) / static_cast<float>(1u << mantissaBits);
		return exponent == 0 ? std::ldexp(fraction, -14) : std::ldexp(1.0f + fraction, static_cast<int>(exponent) - 15);
	}

	bool closeTo(float actual, float expected, float tolerance) { return std::abs(actual - expected) <= tolerance; }

	// Hot reload testinin dosyaları: uygulamanın izlediği klasörlerin dışında; değişiklik cihaza doğrudan bildirilir.
	constexpr std::string_view ReloadShaderPath = "project://Library/RhiTests/Reload.hlsl";
	std::filesystem::path reloadIncludePath() { return FileSystem::resolve("project://Library/RhiTests/ReloadValue.hlsli"); }

	bool writeText(const std::filesystem::path& path, std::string_view text) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << text;
		return static_cast<bool>(file);
	}

	constexpr std::array<std::string_view, 6> NestedTimers = {
		"RhiTests.Buffer", "RhiTests.StorageImage", "RhiTests.Textures", "RhiTests.Indirect", "RhiTests.Depth", "RhiTests.Formats",
	};
}

struct RhiTestLayer::Resources {
	// Silinecekler
	std::vector<BufferHandle> buffers;
	std::vector<TextureHandle> textures;
	std::vector<SamplerHandle> samplers;
	std::vector<ShaderHandle> shaders;
	std::vector<PipelineHandle> pipelines;
	std::vector<ComputePipelineHandle> computePipelines;
	std::vector<ResourceSetHandle> sets;

	SamplerHandle pointSampler, compareSampler;
	PipelineHandle colorPipeline;	// PSColor -> RGBA8, derinliksiz

	// 1) StructuredBuffer -> RWStructuredBuffer, atomik sayaç, define + #include
	BufferHandle input, output, counter, bufferReadback;
	ComputePipelineHandle bufferPipeline;
	ResourceSetHandle bufferSet;

	// 2) RWTexture2D -> bariyer -> pixel shader'da okuma
	TextureHandle image, imageTarget;
	ComputePipelineHandle imagePipeline;
	PipelineHandle copyPipeline;
	ResourceSetHandle imageWriteSet, imageReadSet;
	BufferHandle imageReadback;

	// 3) dizi/küp/3D örnekleme, 4) mip/katman hedefi, 10) compute'un yazdığı küp ve 3D texture
	TextureHandle array, cube, volume, rendered, computeCube, computeVolume, sampleTarget;
	ComputePipelineHandle cubePipeline, volumePipeline;
	PipelineHandle samplePipeline;
	ResourceSetHandle cubeWriteSet, volumeWriteSet, sampleSet;
	BufferHandle sampleReadback, renderedReadback;

	// 5) indirect
	BufferHandle arguments, indexedArguments, indices, indirectCounter, indirectReadback;
	TextureHandle indirectTarget;
	ComputePipelineHandle argumentsPipeline, countPipeline;
	ResourceSetHandle argumentsSet, countSet;

	// 7) salt okunur derinlik + karşılaştırmalı örnekleme (D32 ve D16)
	struct DepthCase {
		Format format = Format::D32_Float;
		TextureHandle depth, target;
		PipelineHandle colorPipeline, comparePipeline;
		ResourceSetHandle compareSet;
		BufferHandle readback;
	};
	std::array<DepthCase, 2> depthCases;

	// 8) formatlar: temizleme (piksel 0) ve çizim (piksel 1)
	struct FormatCase {
		Format format = Format::Unknown;
		ClearColor clear;
		DrawParams draw;
		TextureHandle target;
		PipelineHandle pipeline;
		BufferHandle readback;
	};
	std::array<FormatCase, 4> formatCases;

	// 9) hot reload
	ShaderHandle reloadShader;
	ComputePipelineHandle reloadPipeline;
	ResourceSetHandle reloadSet;
	BufferHandle reloadOutput, reloadReadback;
};

RhiTestLayer::RhiTestLayer() : Layer("RhiTestLayer") {}
RhiTestLayer::~RhiTestLayer() = default;

bool RhiTestLayer::isRequested(const ApplicationCommandLineArgs& args) {
	for (int i = 1; i < args.count; ++i)
		if (args[i] && std::string_view(args[i]) == "--rhi-tests")
			return true;
	return false;
}

bool RhiTestLayer::expect(bool condition, const std::string& label) {
	++m_checks;
	if (!condition) {
		++m_failures;
		++m_apiFailures;
		CATALYST_ERROR("[BAŞARISIZ] {0} / {1}", toString(m_apis[m_apiIndex]), label);
	}
	return condition;
}

void RhiTestLayer::onAttach() {
	Application& app = Application::get();
	m_apis.push_back(app.getGraphicsAPI());
	for (GraphicsAPI api : { GraphicsAPI::OpenGL, GraphicsAPI::Vulkan })
		if (api != m_apis.front() && Device::isSupported(api))
			m_apis.push_back(api);

	// Hot reload: shader ve include'u Library'de (ilk değerle).
	writeText(FileSystem::resolve(ReloadShaderPath), "// RhiTestLayer üretir (hot reload testi).\n#include \"ReloadValue.hlsli\"\n"
		"RWStructuredBuffer<uint> u_Output : register(u0);\n[numthreads(1, 1, 1)]\nvoid CSMain() { u_Output[0] = RELOAD_VALUE; }\n");
	writeText(reloadIncludePath(), std::format("#define RELOAD_VALUE {}\n", ReloadFirst));

	createResources();
	CATALYST_INFO("RHI testleri: API'ler: {0}{1}{2}", toString(m_apis.front()), m_apis.size() > 1 ? " -> " : "", m_apis.size() > 1 ? toString(m_apis[1]) : "");
}

void RhiTestLayer::onDetach() {
	if (!m_resources)
		return;
	Device& device = Application::get().getGraphicsDevice();
	Resources& r = *m_resources;
	for (ResourceSetHandle set : r.sets)
		device.destroyResourceSet(set);
	for (ComputePipelineHandle pipeline : r.computePipelines)
		device.destroyPipeline(pipeline);
	for (PipelineHandle pipeline : r.pipelines)
		device.destroyPipeline(pipeline);
	for (ShaderHandle shader : r.shaders)
		device.destroyShader(shader);
	for (SamplerHandle sampler : r.samplers)
		device.destroySampler(sampler);
	for (TextureHandle texture : r.textures)
		device.destroyTexture(texture);
	for (BufferHandle buffer : r.buffers)
		device.destroyBuffer(buffer);
	m_resources.reset();
}

void RhiTestLayer::onEvent(Event& event) {
	if (event.getEventType() != EventType::GraphicsDeviceRecreated)
		return;
	// Yeni API'de baştan: kaynakları cihaz desc'lerinden yeniden kurdu.
	m_phase = Phase::Run;
	m_phaseFrames = 0;
	m_apiFailures = 0;
	m_foundTimers.clear();
}

void RhiTestLayer::createResources() {
	Device& device = Application::get().getGraphicsDevice();
	m_resources = std::make_unique<Resources>();
	Resources& r = *m_resources;

	const auto buffer = [&](const BufferDesc& desc, std::span<const std::byte> data = {}) {
		r.buffers.push_back(device.createBuffer(desc, data));
		return r.buffers.back();
	};
	const auto storageBuffer = [&](uint64_t size, const char* name, BufferUsage extra = BufferUsage::None) {
		return buffer({ .size = size, .usage = BufferUsage::Storage | extra, .debugName = name });
	};
	const auto readback = [&](uint64_t size, const char* name) {
		return buffer({ .size = size, .usage = BufferUsage::CopyDst, .memory = MemoryType::Readback, .recreatePolicy = RecreatePolicy::OwnerReuploads,
			.debugName = name });
	};
	const auto texture = [&](const TextureDesc& desc, std::span<const std::byte> data = {}) {
		r.textures.push_back(device.createTexture(desc, data));
		return r.textures.back();
	};
	const auto target = [&](uint32_t width, uint32_t height, Format format, const char* name) {
		return texture({ .width = width, .height = height, .format = format, .usage = TextureUsage::ColorAttachment, .debugName = name });
	};
	const auto shader = [&](const char* path, const char* entry, bool compute, std::vector<std::string> defines = {}) {
		ShaderDesc desc{ .path = path, .debugName = std::format("RhiTests.{}", entry), .defines = std::move(defines) };
		if (compute)
			desc.computeEntry = entry;
		else
			desc.fragmentEntry = entry;
		r.shaders.push_back(device.createShader(desc));
		return r.shaders.back();
	};
	const auto computePipeline = [&](ShaderHandle handle, const char* name) {
		r.computePipelines.push_back(device.createComputePipeline({ .shader = handle, .debugName = name }));
		return r.computePipelines.back();
	};
	const auto graphicsPipeline = [&](ShaderHandle handle, Format color, Format depth, const char* name, CompareOp compare = CompareOp::LessOrEqual) {
		GraphicsPipelineDesc desc;
		desc.shader = handle;
		desc.rasterizer.cullMode = CullMode::None;
		// Salt okunur derinlikli pass'te de bilerek yazma açık: cihaz kapatmalı.
		desc.depthStencil = { .depthTest = depth != Format::Unknown, .depthWrite = depth != Format::Unknown, .depthCompare = compare };
		desc.colorFormats = { color };
		desc.depthFormat = depth;
		desc.debugName = name;
		r.pipelines.push_back(device.createGraphicsPipeline(desc));
		return r.pipelines.back();
	};
	const auto resourceSet = [&](ResourceSetDesc desc) {
		r.sets.push_back(device.createResourceSet(desc));
		return r.sets.back();
	};

	constexpr const char* Compute = "project://rhi-tests/RhiCompute.hlsl";
	constexpr const char* Graphics = "project://rhi-tests/RhiGraphics.hlsl";
	r.samplers.push_back(device.createSampler({ .minFilter = Filter::Nearest, .magFilter = Filter::Nearest, .mipFilter = Filter::Nearest,
		.addressU = AddressMode::ClampToEdge, .addressV = AddressMode::ClampToEdge, .addressW = AddressMode::ClampToEdge, .debugName = "RhiTests.Point" }));
	r.pointSampler = r.samplers.back();
	// Lineer filtreli karşılaştırma (PCF): derinlik her yerde aynı olduğundan sonuç yine 0 ya da 1.
	r.samplers.push_back(device.createSampler({ .addressU = AddressMode::ClampToEdge, .addressV = AddressMode::ClampToEdge,
		.debugName = "RhiTests.Compare", .compareEnabled = true, .compareOp = CompareOp::LessOrEqual }));
	r.compareSampler = r.samplers.back();
	const ShaderHandle colorShader = shader(Graphics, "PSColor", false);
	r.colorPipeline = graphicsPipeline(colorShader, Format::R8G8B8A8_UNorm, Format::Unknown, "RhiTests.Color");

	// 1) Buffer
	std::array<uint32_t, BufferElements> inputValues{};
	for (uint32_t i = 0; i < BufferElements; ++i)
		inputValues[i] = i;
	r.input = buffer({ .size = sizeof(inputValues), .usage = BufferUsage::Storage, .debugName = "RhiTests.Input" }, std::as_bytes(std::span(inputValues)));
	r.output = storageBuffer(sizeof(inputValues), "RhiTests.Output");
	r.counter = storageBuffer(4, "RhiTests.Counter");
	r.bufferReadback = readback(sizeof(inputValues) + 4, "RhiTests.BufferReadback");
	r.bufferPipeline = computePipeline(shader(Compute, "BufferMain", true, { std::format("DEFINE_VALUE={}", DefineValue) }), "RhiTests.Buffer");
	r.bufferSet = resourceSet({ .debugName = "RhiTests.Buffer", .structuredBuffers = { { .binding = 0, .buffer = r.input } },
		.storageBuffers = { { .binding = 0, .buffer = r.output }, { .binding = 1, .buffer = r.counter } } });

	// 2) RWTexture2D
	r.image = texture({ .width = ImageSize, .height = ImageSize, .usage = TextureUsage::Storage | TextureUsage::Sampled, .debugName = "RhiTests.Image" });
	r.imageTarget = target(ImageSize, ImageSize, Format::R8G8B8A8_UNorm, "RhiTests.ImageTarget");
	r.imageReadback = readback(ImageSize * ImageSize * 4, "RhiTests.ImageReadback");
	r.imagePipeline = computePipeline(shader(Compute, "ImageMain", true), "RhiTests.Image");
	r.copyPipeline = graphicsPipeline(shader(Graphics, "PSCopy", false), Format::R8G8B8A8_UNorm, Format::Unknown, "RhiTests.Copy");
	r.imageWriteSet = resourceSet({ .debugName = "RhiTests.ImageWrite", .storageTextures = { { .binding = 3, .texture = r.image } } });
	r.imageReadSet = resourceSet({ .textures = { { .binding = 0, .texture = r.image } }, .debugName = "RhiTests.ImageRead" });

	// 3) Dizi (3 katman), küp (6 yüz), 3D (2 dilim): 2x2, her katman/dilim tek renk.
	std::vector<Pixel> pixels;
	for (uint32_t layer = 0; layer < 3; ++layer)
		pixels.insert(pixels.end(), 4, arrayColor(layer));
	r.array = texture({ .width = 2, .height = 2, .debugName = "RhiTests.Array", .dimension = TextureDimension::Texture2DArray, .arrayLayers = 3 },
		pixelBytes(pixels));
	pixels.clear();
	for (uint32_t face = 0; face < 6; ++face)
		pixels.insert(pixels.end(), 4, cubeColor(face));
	r.cube = texture({ .width = 2, .height = 2, .debugName = "RhiTests.Cube", .dimension = TextureDimension::TextureCube, .arrayLayers = 6 },
		pixelBytes(pixels));
	pixels.clear();
	for (uint32_t slice = 0; slice < 2; ++slice)
		pixels.insert(pixels.end(), 4, volumeColor(slice));
	r.volume = texture({ .width = 2, .height = 2, .debugName = "RhiTests.Volume", .dimension = TextureDimension::Texture3D, .depth = 2 },
		pixelBytes(pixels));

	// 4) Mip/katman hedefi
	r.rendered = texture({ .width = RenderedSize, .height = RenderedSize, .mipLevels = 2, .usage = TextureUsage::ColorAttachment | TextureUsage::Sampled,
		.debugName = "RhiTests.Rendered", .dimension = TextureDimension::Texture2DArray, .arrayLayers = 2 });
	r.renderedReadback = readback((RenderedSize / 2) * (RenderedSize / 2) * 4 * 2, "RhiTests.RenderedReadback");

	// 10) Compute'un yazdığı küp (RWTexture2DArray) ve 3D texture (RWTexture3D, r32f)
	r.computeCube = texture({ .width = 4, .height = 4, .usage = TextureUsage::Storage | TextureUsage::Sampled, .debugName = "RhiTests.ComputeCube",
		.dimension = TextureDimension::TextureCube, .arrayLayers = 6 });
	r.computeVolume = texture({ .width = 4, .height = 4, .format = Format::R32_Float, .usage = TextureUsage::Storage | TextureUsage::Sampled,
		.debugName = "RhiTests.ComputeVolume", .dimension = TextureDimension::Texture3D, .depth = 4 });
	r.cubePipeline = computePipeline(shader(Compute, "CubeMain", true), "RhiTests.Cube");
	r.volumePipeline = computePipeline(shader(Compute, "VolumeMain", true), "RhiTests.Volume");
	r.cubeWriteSet = resourceSet({ .debugName = "RhiTests.CubeWrite", .storageTextures = { { .binding = 4, .texture = r.computeCube } } });
	r.volumeWriteSet = resourceSet({ .debugName = "RhiTests.VolumeWrite", .storageTextures = { { .binding = 5, .texture = r.computeVolume } } });

	r.sampleTarget = target(SampleWidth, 1, Format::R8G8B8A8_UNorm, "RhiTests.SampleTarget");
	r.sampleReadback = readback(SampleWidth * 4, "RhiTests.SampleReadback");
	r.samplePipeline = graphicsPipeline(shader(Graphics, "PSSample", false), Format::R8G8B8A8_UNorm, Format::Unknown, "RhiTests.Sample");
	r.sampleSet = resourceSet({
		.textures = {
			{ .binding = 1, .texture = r.array },
			{ .binding = 2, .texture = r.cube },
			{ .binding = 3, .texture = r.volume },
			{ .binding = 4, .texture = r.array, .subresource = { .baseLayer = 2, .layerCount = 1 } },
			{ .binding = 5, .texture = r.cube },
			{ .binding = 6, .texture = r.rendered, .subresource = { .baseMip = 1, .mipCount = 1, .baseLayer = 1, .layerCount = 1 } },
			{ .binding = 7, .texture = r.computeCube },
			{ .binding = 8, .texture = r.computeVolume },
		},
		.samplers = { { .binding = 0, .sampler = r.pointSampler } },
		.debugName = "RhiTests.Sample",
	});

	// 5) Indirect: argümanları compute yazar; indexed argümanlar CPU'dan.
	r.arguments = storageBuffer(32, "RhiTests.Arguments", BufferUsage::Indirect);
	const std::array<DrawIndexedIndirectArguments, 2> indexedArguments = { { { 3, 1, 0, 0, 0 }, { 3, 0, 0, 0, 0 } } };	// ikincisi boş çizim
	r.indexedArguments = buffer({ .size = sizeof(indexedArguments), .usage = BufferUsage::Indirect, .debugName = "RhiTests.IndexedArguments" },
		std::as_bytes(std::span(indexedArguments)));
	const std::array<uint32_t, 3> indices = { 0, 1, 2 };
	r.indices = buffer({ .size = sizeof(indices), .usage = BufferUsage::Index, .debugName = "RhiTests.Indices" }, std::as_bytes(std::span(indices)));
	r.indirectCounter = storageBuffer(4, "RhiTests.IndirectCounter");
	r.indirectTarget = target(IndirectSize, IndirectSize, Format::R8G8B8A8_UNorm, "RhiTests.IndirectTarget");
	r.indirectReadback = readback(IndirectSize * IndirectSize * 4 + 4, "RhiTests.IndirectReadback");
	r.argumentsPipeline = computePipeline(shader(Compute, "ArgumentsMain", true), "RhiTests.Arguments");
	r.countPipeline = computePipeline(shader(Compute, "CountMain", true), "RhiTests.Count");
	r.argumentsSet = resourceSet({ .debugName = "RhiTests.Arguments", .storageBuffers = { { .binding = 2, .buffer = r.arguments } } });
	r.countSet = resourceSet({ .debugName = "RhiTests.Count", .storageBuffers = { { .binding = 1, .buffer = r.indirectCounter } } });

	// 7) Derinlik: 4x1, D32 ve D16
	const ShaderHandle depthShader = shader(Graphics, "PSDepth", false);
	const Format depthFormats[] = { Format::D32_Float, Format::D16_UNorm };
	for (size_t i = 0; i < r.depthCases.size(); ++i) {
		Resources::DepthCase& c = r.depthCases[i];
		c.format = depthFormats[i];
		const std::string name = std::format("RhiTests.Depth.{}", getFormatName(c.format));
		c.depth = texture({ .width = 4, .height = 1, .format = c.format, .usage = TextureUsage::DepthStencilAttachment | TextureUsage::Sampled, .debugName = name });
		c.target = target(4, 1, Format::R8G8B8A8_UNorm, "RhiTests.DepthTarget");
		c.colorPipeline = graphicsPipeline(colorShader, Format::R8G8B8A8_UNorm, c.format, "RhiTests.DepthColor");
		c.comparePipeline = graphicsPipeline(depthShader, Format::R8G8B8A8_UNorm, c.format, "RhiTests.DepthCompare");
		c.compareSet = resourceSet({ .textures = { { .binding = 9, .texture = c.depth } }, .samplers = { { .binding = 1, .sampler = r.compareSampler } },
			.debugName = name });
		c.readback = readback(4 * 4, "RhiTests.DepthReadback");
	}

	// 8) Formatlar: 2x1 hedef
	r.formatCases[0] = { Format::R16G16_Float, { 0.5f, -2.0f, 0.0f, 1.0f }, drawParams(1.25f, 3.0f, 0.0f, 1.0f) };
	r.formatCases[1] = { Format::R16_Float, { 0.75f, 0.0f, 0.0f, 1.0f }, drawParams(2.5f, 0.0f, 0.0f, 1.0f) };
	r.formatCases[2] = { Format::R11G11B10_Float, { 1.0f, 0.5f, 2.0f, 1.0f }, drawParams(0.25f, 4.0f, 0.125f, 1.0f) };
	r.formatCases[3] = { Format::R10G10B10A2_UNorm, { 1.0f, 0.0f, 0.5f, 1.0f }, drawParams(0.25f, 0.75f, 1.0f, 0.0f) };
	for (Resources::FormatCase& c : r.formatCases) {
		const std::string name = std::format("RhiTests.Format.{}", getFormatName(c.format));
		c.target = texture({ .width = 2, .height = 1, .format = c.format, .usage = TextureUsage::ColorAttachment, .debugName = name });
		c.pipeline = graphicsPipeline(colorShader, c.format, Format::Unknown, name.c_str());
		c.readback = readback(2 * getFormatSize(c.format), "RhiTests.FormatReadback");
	}

	// 9) Hot reload
	r.reloadShader = shader(ReloadShaderPath.data(), "CSMain", true);
	r.reloadPipeline = computePipeline(r.reloadShader, "RhiTests.Reload");
	r.reloadOutput = storageBuffer(4, "RhiTests.ReloadOutput");
	r.reloadReadback = readback(4, "RhiTests.ReloadReadback");
	r.reloadSet = resourceSet({ .debugName = "RhiTests.Reload", .storageBuffers = { { .binding = 0, .buffer = r.reloadOutput } } });
}

void RhiTestLayer::recordTests(CommandList& cmd) {
	Resources& r = *m_resources;

	// 1) Compute: StructuredBuffer okur, RWStructuredBuffer'a yazar, atomik sayaç (fillBuffer'la başlatılmış).
	{
		ScopedGpuZone zone(cmd, "RhiTests.Buffer");
		cmd.fillBuffer(r.counter, 0, 0, CounterStart);
		cmd.setComputePipeline(r.bufferPipeline);
		cmd.bindResourceSet(0, r.bufferSet);
		cmd.pushConstants(ComputeParams{ BufferElements, BufferAdd });
		cmd.dispatch((BufferElements + 63) / 64);
		const BufferBarrier toCopy[] = {
			{ r.output, ResourceState::StorageReadWrite, ResourceState::CopySource },
			{ r.counter, ResourceState::StorageReadWrite, ResourceState::CopySource },
		};
		cmd.barrier({}, toCopy);
		cmd.copyBuffer(r.output, 0, r.bufferReadback, 0, BufferElements * 4);
		cmd.copyBuffer(r.counter, 0, r.bufferReadback, BufferElements * 4, 4);
	}

	// 2) RWTexture2D: compute yazar, bariyer, pixel shader okur.
	{
		ScopedGpuZone zone(cmd, "RhiTests.StorageImage");
		cmd.barrier(TextureBarrier{ r.image, ResourceState::ShaderRead, ResourceState::StorageReadWrite });
		cmd.setComputePipeline(r.imagePipeline);
		cmd.bindResourceSet(0, r.imageWriteSet);
		cmd.pushConstants(ComputeParams{ 0, 0, ImageSize, ImageSize });
		cmd.dispatch(ImageSize / 8, ImageSize / 8);
		cmd.barrier(TextureBarrier{ r.image, ResourceState::StorageReadWrite, ResourceState::ShaderRead });

		RenderingInfo pass;
		pass.colorAttachments.push_back({ .texture = r.imageTarget, .loadOp = LoadOp::DontCare });
		cmd.beginRendering(pass);
		cmd.setPipeline(r.copyPipeline);
		cmd.bindResourceSet(0, r.imageReadSet);
		cmd.pushConstants(drawParams(0.0f, 0.0f, 0.0f, 0.0f));
		cmd.draw(3);
		cmd.endRendering();
		cmd.copyTextureToBuffer(r.imageTarget, 0, {}, r.imageReadback);
	}

	{
		ScopedGpuZone zone(cmd, "RhiTests.Textures");
		// 4) Dizinin mip 1'ine, iki katmana ayrı ayrı çizim (katman 1'de bir piksele de üçgen).
		for (uint32_t layer = 0; layer < 2; ++layer) {
			RenderingInfo pass;
			pass.colorAttachments.push_back({ .texture = r.rendered, .clearColor = clearOf(layer == 0 ? RenderedLayer0 : RenderedLayer1), .mipLevel = 1,
				.arrayLayer = layer });
			cmd.beginRendering(pass);
			if (layer == 1) {
				cmd.setPipeline(r.colorPipeline);
				cmd.pushConstants(drawParams(1.0f, 1.0f, 0.0f, 1.0f));
				cmd.setScissor({ 1, 1, 1, 1 });
				cmd.draw(3);
			}
			cmd.endRendering();
		}
		cmd.copyTextureToBuffer(r.rendered, 1, {}, r.renderedReadback);	// mip 1, iki katman

		// 10) Compute küpün yüzlerine (RWTexture2DArray, z = yüz) ve 3D texture'a yazar.
		const TextureBarrier toStorage[] = {
			{ r.computeCube, ResourceState::ShaderRead, ResourceState::StorageReadWrite },
			{ r.computeVolume, ResourceState::ShaderRead, ResourceState::StorageReadWrite },
		};
		cmd.barrier(toStorage);
		cmd.setComputePipeline(r.cubePipeline);
		cmd.bindResourceSet(0, r.cubeWriteSet);
		cmd.dispatch(1, 1, 6);
		cmd.setComputePipeline(r.volumePipeline);
		cmd.bindResourceSet(0, r.volumeWriteSet);
		cmd.dispatch(1, 1, 1);
		const TextureBarrier toRead[] = {
			{ r.computeCube, ResourceState::StorageReadWrite, ResourceState::ShaderRead },
			{ r.computeVolume, ResourceState::StorageReadWrite, ResourceState::ShaderRead },
		};
		cmd.barrier(toRead);

		// 3) Hepsi tek pass'te örneklenir.
		RenderingInfo pass;
		pass.colorAttachments.push_back({ .texture = r.sampleTarget, .loadOp = LoadOp::DontCare });
		cmd.beginRendering(pass);
		cmd.setPipeline(r.samplePipeline);
		cmd.bindResourceSet(0, r.sampleSet);
		cmd.draw(3);
		cmd.endRendering();
		cmd.copyTextureToBuffer(r.sampleTarget, 0, {}, r.sampleReadback);
	}

	// 5) Indirect: argümanları compute yazar; drawIndirect, drawIndexedIndirect (CPU'dan, iki çizim) ve dispatchIndirect.
	{
		ScopedGpuZone zone(cmd, "RhiTests.Indirect");
		cmd.barrier(BufferBarrier{ r.arguments, ResourceState::IndirectArgument, ResourceState::StorageReadWrite });
		cmd.setComputePipeline(r.argumentsPipeline);
		cmd.bindResourceSet(0, r.argumentsSet);
		cmd.dispatch(1);
		cmd.barrier(BufferBarrier{ r.arguments, ResourceState::StorageReadWrite, ResourceState::IndirectArgument });

		RenderingInfo pass;
		pass.colorAttachments.push_back({ .texture = r.indirectTarget, .clearColor = { 0.0f, 0.0f, 0.0f, 1.0f } });
		cmd.beginRendering(pass);
		cmd.setPipeline(r.colorPipeline);
		cmd.pushConstants(drawParams(unorm(IndirectColor[0]), unorm(IndirectColor[1]), unorm(IndirectColor[2]), 1.0f));
		cmd.drawIndirect(r.arguments, 0, 1, 0);
		cmd.setIndexBuffer(r.indices, IndexType::U32);
		cmd.pushConstants(drawParams(1.0f, 0.0f, 1.0f, 1.0f));
		cmd.setScissor({ 0, 0, 1, 1 });
		cmd.drawIndexedIndirect(r.indexedArguments, 0, 2, 0);
		cmd.endRendering();
		cmd.copyTextureToBuffer(r.indirectTarget, 0, {}, r.indirectReadback);

		cmd.fillBuffer(r.indirectCounter, 0, 0, 0);
		cmd.setComputePipeline(r.countPipeline);
		cmd.bindResourceSet(0, r.countSet);
		cmd.dispatchIndirect(r.arguments, sizeof(DrawIndirectArguments));
		cmd.barrier(BufferBarrier{ r.indirectCounter, ResourceState::StorageReadWrite, ResourceState::CopySource });
		cmd.copyBuffer(r.indirectCounter, 0, r.indirectReadback, IndirectSize * IndirectSize * 4, 4);
	}

	// 7) Derinlik 0.25 yazılır; sonra salt okunur derinlikle test + karşılaştırmalı örnekleme aynı pass'te.
	{
		ScopedGpuZone zone(cmd, "RhiTests.Depth");
		for (const Resources::DepthCase& c : r.depthCases) {
			RenderingInfo write;
			write.colorAttachments.push_back({ .texture = c.target, .clearColor = { 0.0f, 0.0f, 0.0f, 1.0f } });
			write.hasDepth = true;
			write.depthAttachment = { .texture = c.depth, .loadOp = LoadOp::Clear, .storeOp = StoreOp::Store, .clearDepth = 1.0f };
			cmd.beginRendering(write);
			cmd.setPipeline(c.colorPipeline);
			cmd.pushConstants(drawParams(0.0f, 0.0f, 0.0f, 1.0f, 0.25f));
			cmd.draw(3);
			cmd.endRendering();

			RenderingInfo read;
			read.colorAttachments.push_back({ .texture = c.target, .clearColor = { 0.0f, 0.0f, 0.0f, 1.0f } });
			read.hasDepth = true;
			read.depthAttachment = { .texture = c.depth, .loadOp = LoadOp::Load, .storeOp = StoreOp::Store, .readOnly = true };
			cmd.beginRendering(read);
			cmd.setPipeline(c.comparePipeline);
			cmd.bindResourceSet(0, c.compareSet);
			cmd.pushConstants(drawParams(1.0f, 1.0f, 0.0f, 1.0f, 0.1f));	// önde: geçer (pipeline yazmak istese de yazılmaz)
			cmd.draw(3);
			cmd.setPipeline(c.colorPipeline);
			cmd.pushConstants(drawParams(1.0f, 0.0f, 1.0f, 1.0f, 0.5f));	// arkada: hiçbir pikselde geçmez
			cmd.draw(3);
			cmd.setScissor({ 3, 0, 1, 1 });
			cmd.pushConstants(drawParams(0.0f, 1.0f, 1.0f, 1.0f, 0.2f));	// 0.1 yazılmadıysa geçer
			cmd.draw(3);
			cmd.endRendering();
			cmd.copyTextureToBuffer(c.target, 0, {}, c.readback);
		}
	}

	// 8) Formatlar: piksel 0 temizleme rengi, piksel 1 çizim.
	{
		ScopedGpuZone zone(cmd, "RhiTests.Formats");
		for (const Resources::FormatCase& c : r.formatCases) {
			RenderingInfo pass;
			pass.colorAttachments.push_back({ .texture = c.target, .clearColor = c.clear });
			cmd.beginRendering(pass);
			cmd.setPipeline(c.pipeline);
			cmd.pushConstants(c.draw);
			cmd.setScissor({ 1, 0, 1, 1 });
			cmd.draw(3);
			cmd.endRendering();
			cmd.copyTextureToBuffer(c.target, 0, {}, c.readback);
		}
	}
}

void RhiTestLayer::recordReload(CommandList& cmd) {
	Resources& r = *m_resources;
	ScopedGpuZone zone(cmd, "RhiTests.Reload");
	cmd.setComputePipeline(r.reloadPipeline);
	cmd.bindResourceSet(0, r.reloadSet);
	cmd.dispatch(1);
	cmd.barrier(BufferBarrier{ r.reloadOutput, ResourceState::StorageReadWrite, ResourceState::CopySource });
	cmd.copyBuffer(r.reloadOutput, 0, r.reloadReadback, 0, 4);
}

void RhiTestLayer::checkShaders() {
	Device& device = Application::get().getGraphicsDevice();
	const std::vector<ShaderHandle>& ours = m_resources->shaders;
	for (const ShaderStatus& status : device.getShaderStatuses()) {
		if (std::find(ours.begin(), ours.end(), status.handle) == ours.end())
			continue;
		if (!expect(status.compiled, std::format("shader derlendi: {}", status.name)))
			CATALYST_ERROR("{0}", status.lastError);
	}
}

void RhiTestLayer::verifyTests() {
	Device& device = Application::get().getGraphicsDevice();
	Resources& r = *m_resources;
	const auto read = [&](BufferHandle buffer, size_t size) {
		std::vector<uint8_t> bytes(size);
		if (!expect(device.readBuffer(buffer, std::as_writable_bytes(std::span(bytes))), "readBuffer"))
			bytes.assign(size, 0);
		return bytes;
	};
	const auto word = [](const std::vector<uint8_t>& bytes, size_t index) {
		uint32_t value = 0;
		std::memcpy(&value, bytes.data() + index * 4, 4);
		return value;
	};
	// Pikseller: ilk farklı piksel log'a.
	const auto pixelsMatch = [&](const std::string& label, const std::vector<uint8_t>& bytes, uint32_t width, uint32_t count, auto expected) {
		for (uint32_t i = 0; i < count; ++i) {
			const Pixel want = expected(i % width, i / width);
			if (std::memcmp(bytes.data() + i * 4, want.data(), 4) != 0) {
				expect(false, std::format("{}: piksel ({}, {}) = {}, beklenen {}", label, i % width, i / width, pixelText(bytes.data() + i * 4),
					pixelText(want.data())));
				return;
			}
		}
		expect(true, label);
	};

	// Önceki frame (Run): çizim atlanmadı, bütün dispatch'ler kaydedildi.
	const CommandListStats& stats = device.getLastFrameStats();
	expect(stats.skippedDraws == 0, std::format("atlanan çizim yok ({})", stats.skippedDraws));
	expect(stats.dispatches == 7, std::format("dispatch sayısı {} (beklenen 7)", stats.dispatches));

	// 1) Buffer
	{
		const std::vector<uint8_t> bytes = read(r.bufferReadback, BufferElements * 4 + 4);
		bool ok = true;
		for (uint32_t i = 0; i < BufferElements && ok; ++i) {
			const uint32_t want = i * 3 + BufferAdd + DefineValue;
			ok = expect(word(bytes, i) == want, std::format("compute buffer [{}] = {} (beklenen {})", i, word(bytes, i), want));
		}
		const uint32_t counter = word(bytes, BufferElements);
		expect(counter == CounterStart + BufferElements, std::format("atomik sayaç {} (beklenen {})", counter, CounterStart + BufferElements));
	}
	// 2) RWTexture2D
	pixelsMatch("RWTexture2D -> örnekleme", read(r.imageReadback, ImageSize * ImageSize * 4), ImageSize, ImageSize * ImageSize, [](uint32_t x, uint32_t y) {
		return Pixel{ static_cast<uint8_t>(x * 16), static_cast<uint8_t>(y * 16), 128, 255 };
	});
	// 3) + 10) Texture şekilleri
	{
		const std::array<const char*, SampleWidth> labels = {
			"dizi katman 0", "dizi katman 1", "dizi katman 2", "küp +X", "küp -X", "küp +Y", "küp -Y", "küp +Z", "küp -Z", "3D dilim 0", "3D dilim 1",
			"Texture2D <- dizinin katman 2'si", "küp Texture2DArray olarak", "çizilen mip 1 / katman 1", "compute küp (-Y)", "compute 3D (r32f)",
		};
		const std::vector<uint8_t> bytes = read(r.sampleReadback, SampleWidth * 4);
		for (uint32_t x = 0; x < SampleWidth; ++x) {
			Pixel want{};
			if (x < 3) want = arrayColor(x);
			else if (x < 9) want = cubeColor(x - 3);
			else if (x < 11) want = volumeColor(x - 9);
			else if (x == 11) want = arrayColor(2);
			else if (x == 12) want = cubeColor(4);
			else if (x == 13) want = RenderedLayer1;
			else if (x == 14) want = { (3 + 1) * 30, 10, 0, 255 };
			else want = { 3 * 40 + 1, 0, 0, 255 };
			expect(std::memcmp(bytes.data() + x * 4, want.data(), 4) == 0,
				std::format("örnekleme: {} = {}, beklenen {}", labels[x], pixelText(bytes.data() + x * 4), pixelText(want.data())));
		}
	}
	// 4) Mip 1'e katman katman çizim
	{
		constexpr uint32_t mip = RenderedSize / 2;
		const std::vector<uint8_t> bytes = read(r.renderedReadback, mip * mip * 4 * 2);
		pixelsMatch("mip 1 / katman 0 hedefi", bytes, mip, mip * mip, [](uint32_t, uint32_t) { return RenderedLayer0; });
		const std::vector<uint8_t> layer1(bytes.begin() + mip * mip * 4, bytes.end());
		pixelsMatch("mip 1 / katman 1 hedefi", layer1, mip, mip * mip, [](uint32_t x, uint32_t y) { return x == 1 && y == 1 ? RenderedDraw : RenderedLayer1; });
	}
	// 5) Indirect
	{
		const std::vector<uint8_t> bytes = read(r.indirectReadback, IndirectSize * IndirectSize * 4 + 4);
		pixelsMatch("drawIndirect + drawIndexedIndirect", bytes, IndirectSize, IndirectSize * IndirectSize,
			[](uint32_t x, uint32_t y) { return x == 0 && y == 0 ? IndexedColor : IndirectColor; });
		const uint32_t counter = word(bytes, IndirectSize * IndirectSize);
		expect(counter == IndirectThreads, std::format("dispatchIndirect sayacı {} (beklenen {})", counter, IndirectThreads));
	}
	// 7) Salt okunur derinlik + karşılaştırma
	for (const Resources::DepthCase& c : r.depthCases) {
		const std::vector<uint8_t> bytes = read(c.readback, 4 * 4);
		pixelsMatch(std::format("salt okunur derinlik + SampleCmp ({})", getFormatName(c.format)), bytes, 4, 4, [](uint32_t x, uint32_t) {
			constexpr std::array<Pixel, 4> expected = { { { 255, 0, 0, 255 }, { 0, 0, 0, 255 }, { 255, 0, 0, 255 }, { 0, 255, 255, 255 } } };
			return expected[x];
		});
	}
	// 8) Formatlar
	{
		const Resources::FormatCase& rg16 = r.formatCases[0];
		const std::vector<uint8_t> bytes = read(rg16.readback, 8);
		std::array<uint16_t, 4> halves{};
		std::memcpy(halves.data(), bytes.data(), 8);
		expect(halfToFloat(halves[0]) == 0.5f && halfToFloat(halves[1]) == -2.0f && halfToFloat(halves[2]) == 1.25f && halfToFloat(halves[3]) == 3.0f,
			std::format("R16G16_Float: ({}, {}) ({}, {})", halfToFloat(halves[0]), halfToFloat(halves[1]), halfToFloat(halves[2]), halfToFloat(halves[3])));
	}
	{
		const std::vector<uint8_t> bytes = read(r.formatCases[1].readback, 4);
		std::array<uint16_t, 2> halves{};
		std::memcpy(halves.data(), bytes.data(), 4);
		expect(halfToFloat(halves[0]) == 0.75f && halfToFloat(halves[1]) == 2.5f, std::format("R16_Float: {} {}", halfToFloat(halves[0]), halfToFloat(halves[1])));
	}
	{
		const std::vector<uint8_t> bytes = read(r.formatCases[2].readback, 8);
		const auto decode = [&](size_t pixel) {
			const uint32_t bits = word(bytes, pixel);
			return std::array<float, 3>{ smallFloat(bits & 0x7FFu, 6), smallFloat((bits >> 11) & 0x7FFu, 6), smallFloat(bits >> 22, 5) };
		};
		const std::array<float, 3> clear = decode(0), drawn = decode(1);
		expect(clear == std::array<float, 3>{ 1.0f, 0.5f, 2.0f } && drawn == std::array<float, 3>{ 0.25f, 4.0f, 0.125f },
			std::format("R11G11B10_Float: ({}, {}, {}) ({}, {}, {})", clear[0], clear[1], clear[2], drawn[0], drawn[1], drawn[2]));
	}
	{
		const std::vector<uint8_t> bytes = read(r.formatCases[3].readback, 8);
		const auto decode = [&](size_t pixel) {
			const uint32_t bits = word(bytes, pixel);
			return std::array<float, 4>{ (bits & 1023u) / 1023.0f, ((bits >> 10) & 1023u) / 1023.0f, ((bits >> 20) & 1023u) / 1023.0f, (bits >> 30) / 3.0f };
		};
		const std::array<float, 4> clear = decode(0), drawn = decode(1);
		constexpr float tolerance = 1.0f / 1023.0f;
		const bool ok = closeTo(clear[0], 1.0f, tolerance) && closeTo(clear[1], 0.0f, tolerance) && closeTo(clear[2], 0.5f, tolerance) && clear[3] == 1.0f
			&& closeTo(drawn[0], 0.25f, tolerance) && closeTo(drawn[1], 0.75f, tolerance) && closeTo(drawn[2], 1.0f, tolerance) && drawn[3] == 0.0f;
		expect(ok, std::format("R10G10B10A2_UNorm: ({:.3f}, {:.3f}, {:.3f}, {:.3f}) ({:.3f}, {:.3f}, {:.3f}, {:.3f})", clear[0], clear[1], clear[2], clear[3],
			drawn[0], drawn[1], drawn[2], drawn[3]));
	}
	// 9) Hot reload'dan önceki değer
	verifyReload(ReloadFirst);
}

void RhiTestLayer::verifyReload(uint32_t expected) {
	Device& device = Application::get().getGraphicsDevice();
	uint32_t value = 0;
	expect(device.readBuffer(m_resources->reloadReadback, std::as_writable_bytes(std::span(&value, 1))), "readBuffer (hot reload)");
	expect(value == expected, std::format("hot reload: shader {} yazdı (beklenen {})", value, expected));
}

bool RhiTestLayer::changeReloadValue(uint32_t value) {
	// Yalnızca include değişir: shader'ın kendisi aynı. Cihaz include'u bağımlılık olarak bilmeli.
	const std::filesystem::path include = reloadIncludePath();
	if (!expect(writeText(include, std::format("#define RELOAD_VALUE {}\n", value)), "hot reload: include yazıldı"))
		return false;
	const FileChange change{ .action = FileChange::Action::Modified, .path = include };
	const std::vector<ShaderHandle> reloaded = Application::get().getGraphicsDevice().onFilesChanged(std::span(&change, 1));
	return expect(std::find(reloaded.begin(), reloaded.end(), m_resources->reloadShader) != reloaded.end(),
		std::format("hot reload: include değişince shader yeniden derlendi ({} shader)", reloaded.size()));
}

void RhiTestLayer::scanTimings() {
	for (const GpuTiming& timing : Application::get().getGraphicsDevice().getGpuTimings()) {
		const bool expected = (timing.depth == 0 && timing.name == "RhiTests.Frame")
			|| (timing.depth == 1 && std::find(NestedTimers.begin(), NestedTimers.end(), timing.name) != NestedTimers.end());
		if (!expected || timing.milliseconds < 0.0 || timing.milliseconds > 1000.0)
			continue;
		if (std::find(m_foundTimers.begin(), m_foundTimers.end(), timing.name) == m_foundTimers.end())
			m_foundTimers.push_back(timing.name);
	}
}

void RhiTestLayer::checkTimings() {
	if (!Application::get().getGraphicsDevice().getInfo().gpuTimers) {
		CATALYST_WARN("RHI testleri: {0} GPU zaman ölçümünü desteklemiyor, atlandı.", toString(m_apis[m_apiIndex]));
		return;
	}
	const auto found = [&](std::string_view name) { return std::find(m_foundTimers.begin(), m_foundTimers.end(), name) != m_foundTimers.end(); };
	expect(found("RhiTests.Frame"), "GPU zamanı: RhiTests.Frame (seviye 0)");
	for (std::string_view name : NestedTimers)
		expect(found(name), std::format("GPU zamanı: {} (seviye 1)", name));
}

void RhiTestLayer::finishApi() {
	Application& app = Application::get();
	CATALYST_INFO("RHI testleri / {0}: {1}", toString(m_apis[m_apiIndex]), m_apiFailures == 0 ? "GEÇTİ" : std::format("{} başarısız", m_apiFailures));
	if (++m_apiIndex < m_apis.size()) {
		m_phase = Phase::Switching;
		app.requestGraphicsAPI(m_apis[m_apiIndex]);
		return;
	}
	CATALYST_INFO("RHI testleri bitti: {0} kontrol, {1} başarısız -> {2}", m_checks, m_failures, m_failures == 0 ? "GEÇTİ" : "BAŞARISIZ");
	s_exitCode = static_cast<int>(m_failures);
	m_phase = Phase::Done;
	app.close();
}

void RhiTestLayer::onUpdate(Timestep) {
	if (m_phase == Phase::Switching || m_phase == Phase::Done || !m_resources)
		return;
	Device& device = Application::get().getGraphicsDevice();
	CommandList& cmd = device.getCommandList();
	scanTimings();
	// Her frame'in bütün işi bir zaman aralığında; testlerinkiler onun içinde (seviye 1).
	ScopedGpuZone frame(cmd, "RhiTests.Frame");
	switch (m_phase) {
	case Phase::Run:
		checkShaders();
		recordTests(cmd);
		recordReload(cmd);
		m_phase = Phase::Verify;
		break;
	case Phase::Verify:
		device.waitIdle();
		verifyTests();
		if (changeReloadValue(ReloadSecond))
			recordReload(cmd);
		m_phase = Phase::VerifyReload;
		break;
	case Phase::VerifyReload:
		device.waitIdle();
		verifyReload(ReloadSecond);
		changeReloadValue(ReloadFirst);	// sonraki API ilk değerle başlasın
		m_phase = Phase::Timers;
		m_phaseFrames = 0;
		break;
	case Phase::Timers:
		// Zaman damgaları MaxFramesInFlight frame sonra okunur.
		if (++m_phaseFrames > MaxFramesInFlight + 1) {
			checkTimings();
			finishApi();
		}
		break;
	case Phase::Switching:
	case Phase::Done:
		break;
	}
}
