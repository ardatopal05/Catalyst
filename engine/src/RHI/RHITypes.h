#pragma once
#include "Core/Base.h"
#include "Core/Handle.h"
#include "RHI/VertexLayout.h"

#include <cstdint>
#include <string>
#include <vector>

// RHI (Render Hardware Interface): Vulkan/D3D12 modeline göre tasarlanmış, API'den bağımsız GPU arayüzü.
// OpenGL bu modeli taklit eder, tersi değil (roadmap ilke 3).
//
// Kaynak ömrü (roadmap ilke 11): kullanıcı yalnızca handle görür. Handle'lar API'den bağımsızdır ve
// cihaz yeniden oluşturulduğunda (API değişimi / cihaz kaybı) da geçerli kalır; arkalarındaki
// backend nesnesi yıkılıp desc'inden yeniden kurulur.
namespace Catalyst::RHI {

	// Handle etiketleri. Gerçek kayıtlar RHIDevice.cpp'de tanımlıdır; kullanıcı yalnızca handle görür.
	struct Buffer;
	struct Texture;
	struct Shader;
	struct GraphicsPipeline;
	struct ResourceSet;

	using BufferHandle = Handle<Buffer>;
	using TextureHandle = Handle<Texture>;	// Faz 3; şimdilik geçersiz handle = swapchain'in arka tamponu
	using ShaderHandle = Handle<Shader>;
	using PipelineHandle = Handle<GraphicsPipeline>;
	using ResourceSetHandle = Handle<ResourceSet>;

	// Aynı anda GPU'da işlenebilecek frame sayısı. Frame başına kaynaklar (upload ring, komut tamponları) bu kadar çoğaltılır.
	constexpr uint32_t MaxFramesInFlight = 2;
	// Push constant'ların garanti edilen en büyük boyutu (Vulkan'ın garanti ettiği alt sınır).
	constexpr uint32_t MaxPushConstantSize = 128;

	enum class Format : uint8_t {
		Unknown = 0,
		R8G8B8A8_UNorm, R8G8B8A8_SRGB, B8G8R8A8_UNorm, B8G8R8A8_SRGB,
		R16G16B16A16_Float,
		R32_Float, R32G32_Float, R32G32B32_Float, R32G32B32A32_Float,
		R32_UInt, R32_SInt,
		D32_Float, D24_UNorm_S8_UInt
	};

	// --- Buffer ---

	enum class BufferUsage : uint32_t {
		None     = 0,
		Vertex   = CATALYST_BIT(0),
		Index    = CATALYST_BIT(1),
		Uniform  = CATALYST_BIT(2),
		Storage  = CATALYST_BIT(3),
		CopySrc  = CATALYST_BIT(4),
		CopyDst  = CATALYST_BIT(5),
	};
	constexpr BufferUsage operator|(BufferUsage a, BufferUsage b) { return static_cast<BufferUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); }
	constexpr bool hasFlag(BufferUsage value, BufferUsage flag) { return (static_cast<uint32_t>(value) & static_cast<uint32_t>(flag)) != 0; }

	enum class MemoryType : uint8_t {
		GPUOnly,	// statik veri: oluştururken (initialData) bir kez yazılır
		Upload,		// CPU sık yazar (ör. her frame kamera verisi); backend frames-in-flight için çoğaltabilir
		Readback	// GPU yazar, CPU okur (Faz 7: mouse picking)
	};

	// Cihaz yeniden oluşturulduğunda buffer'ın içeriği nereden gelir?
	enum class RecreatePolicy : uint8_t {
		RetainInitialData,	// initialData'nın CPU kopyası tutulur ve yeniden yüklenir (motorun ürettiği küçük veriler)
		OwnerReuploads		// kopya tutulmaz; sahibi DeviceRecreated olayında veriyi yeniden yazar (asset'ler, dinamik veri)
	};

	struct BufferDesc {
		uint64_t size = 0;
		BufferUsage usage = BufferUsage::None;
		MemoryType memory = MemoryType::GPUOnly;
		RecreatePolicy recreatePolicy = RecreatePolicy::RetainInitialData;
		std::string debugName;
	};

	enum class IndexType : uint8_t { U16, U32 };

	// --- Shader ---

	enum class ShaderStage : uint32_t {
		None     = 0,
		Vertex   = CATALYST_BIT(0),
		Fragment = CATALYST_BIT(1),
	};

	// Tek bir HLSL dosyasındaki vertex + fragment (pixel) shader. Kaynak dosya değişince otomatik yeniden derlenir
	// ve onu kullanan pipeline'lar yeniden oluşturulur (hot reload).
	struct ShaderDesc {
		std::string path;				// sanal yol olabilir: "engine://shaders/Default.hlsl"
		std::string vertexEntry = "VSMain";
		std::string fragmentEntry = "PSMain";
		std::string debugName;
	};

	// --- Pipeline ---

	enum class PrimitiveTopology : uint8_t { TriangleList, TriangleStrip, LineList, LineStrip, PointList };
	enum class CullMode : uint8_t { None, Front, Back };
	enum class FrontFace : uint8_t { CounterClockwise, Clockwise };
	enum class PolygonMode : uint8_t { Fill, Line };
	enum class CompareOp : uint8_t { Never, Less, Equal, LessOrEqual, Greater, NotEqual, GreaterOrEqual, Always };
	enum class BlendFactor : uint8_t { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha, SrcColor, OneMinusSrcColor };
	enum class BlendOp : uint8_t { Add, Subtract, ReverseSubtract, Min, Max };

	struct RasterizerState {
		CullMode cullMode = CullMode::Back;
		FrontFace frontFace = FrontFace::CounterClockwise;
		PolygonMode polygonMode = PolygonMode::Fill;
	};

	struct DepthStencilState {
		bool depthTest = true;
		bool depthWrite = true;
		CompareOp depthCompare = CompareOp::Less;
	};

	struct BlendState {
		bool enabled = false;
		BlendFactor srcColor = BlendFactor::SrcAlpha;
		BlendFactor dstColor = BlendFactor::OneMinusSrcAlpha;
		BlendOp colorOp = BlendOp::Add;
		BlendFactor srcAlpha = BlendFactor::One;
		BlendFactor dstAlpha = BlendFactor::OneMinusSrcAlpha;
		BlendOp alphaOp = BlendOp::Add;
	};

	// Durumların hepsi pipeline oluşturulurken sabitlenir (Vulkan/D3D12 PSO modeli); çizim sırasında global durum yok.
	struct GraphicsPipelineDesc {
		ShaderHandle shader;
		// Vertex buffer slot'u başına bir layout. Eleman i, shader'daki i. vertex girdisine (location i) bağlanır.
		std::vector<VertexLayout> vertexLayouts;
		PrimitiveTopology topology = PrimitiveTopology::TriangleList;
		RasterizerState rasterizer;
		DepthStencilState depthStencil;
		BlendState blend;
		std::vector<Format> colorFormats;		// swapchain için Device::getSwapchainFormat()
		Format depthFormat = Format::Unknown;	// swapchain için Device::getSwapchainDepthFormat()
		std::string debugName;
	};

	// --- Resource set (Vulkan descriptor set / D3D12 descriptor table karşılığı) ---

	// HLSL'de `register(bN, spaceS)`: set = S, binding = N.
	struct BufferBinding {
		uint32_t binding = 0;
		BufferHandle buffer;
		uint64_t offset = 0;
		uint64_t size = 0;	// 0 = buffer'ın tamamı
	};

	struct ResourceSetDesc {
		std::vector<BufferBinding> buffers;
		// Faz 3: texture'lar ve sampler'lar
		std::string debugName;
	};

	// --- Rendering ---

	enum class LoadOp : uint8_t { Load, Clear, DontCare };
	enum class StoreOp : uint8_t { Store, DontCare };

	struct ClearColor { float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f; };

	struct ColorAttachment {
		TextureHandle texture;	// geçersiz = swapchain'in arka tamponu (Faz 3'te render target'lar)
		LoadOp loadOp = LoadOp::Clear;
		StoreOp storeOp = StoreOp::Store;
		ClearColor clearColor;
	};

	struct DepthAttachment {
		TextureHandle texture;	// geçersiz = swapchain'in depth tamponu
		LoadOp loadOp = LoadOp::Clear;
		StoreOp storeOp = StoreOp::DontCare;
		float clearDepth = 1.0f;
	};

	// Vulkan 1.3 "dynamic rendering" modeli: ayrı RenderPass/Framebuffer nesnesi yok.
	struct RenderingInfo {
		std::vector<ColorAttachment> colorAttachments;
		bool hasDepth = false;
		DepthAttachment depthAttachment;
	};

	struct Viewport {
		float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
		float minDepth = 0.0f, maxDepth = 1.0f;
	};

	struct Rect { int32_t x = 0, y = 0; uint32_t width = 0, height = 0; };

	struct DeviceInfo {
		std::string apiName;
		std::string apiVersion;
		std::string deviceName;
		std::string vendor;
	};
}
