#pragma once
#include "Core/Base.h"
#include "Core/Handle.h"
#include "RHI/VertexLayout.h"

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

// RHI (Render Hardware Interface): Vulkan/D3D12 modeline göre tasarlanmış, API'den bağımsız GPU arayüzü.
// OpenGL bu modeli taklit eder, tersi değil (roadmap ilke 3).
//
// Kaynak ömrü (roadmap ilke 11): kullanıcı yalnızca handle görür. Handle'lar API'den bağımsızdır ve
// cihaz yeniden oluşturulduğunda (API değişimi / cihaz kaybı) da geçerli kalır; arkalarındaki
// backend nesnesi yıkılıp desc'inden yeniden kurulur.
namespace Catalyst::RHI {

	// Handle etiketleri. Gerçek kayıtlar RHIResources.h'ta tanımlıdır; kullanıcı yalnızca handle görür.
	struct Buffer;
	struct Texture;
	struct Sampler;
	struct Shader;
	struct GraphicsPipeline;
	struct ResourceSet;

	using BufferHandle = Handle<Buffer>;
	using TextureHandle = Handle<Texture>;
	using SamplerHandle = Handle<Sampler>;
	using ShaderHandle = Handle<Shader>;
	using PipelineHandle = Handle<GraphicsPipeline>;
	using ResourceSetHandle = Handle<ResourceSet>;

	// Aynı anda GPU'da işlenebilecek frame sayısı. Frame başına kaynaklar (upload ring, komut tamponları) bu kadar çoğaltılır.
	constexpr uint32_t MaxFramesInFlight = 2;
	// Push constant'ların garanti edilen en büyük boyutu (Vulkan'ın garanti ettiği alt sınır).
	constexpr uint32_t MaxPushConstantSize = 128;
	constexpr uint32_t MaxColorAttachments = 8;

	// Kaynak bağlama sınırları. HLSL'de `register(bN, spaceS)`: S < MaxResourceSets, N < tipin sınırı.
	constexpr uint32_t MaxResourceSets = 4;
	constexpr uint32_t MaxUniformBuffersPerSet = 8;
	constexpr uint32_t MaxTexturesPerSet = 16;
	constexpr uint32_t MaxSamplersPerSet = 16;

	// Bit bayrağı enum'ları için |, &, |= ve hasFlag.
#define CATALYST_RHI_FLAG_OPERATORS(Enum)                                                                                   \
	constexpr Enum operator|(Enum a, Enum b) {                                                                              \
		return static_cast<Enum>(static_cast<std::underlying_type_t<Enum>>(a) | static_cast<std::underlying_type_t<Enum>>(b)); \
	}                                                                                                                       \
	constexpr Enum operator&(Enum a, Enum b) {                                                                              \
		return static_cast<Enum>(static_cast<std::underlying_type_t<Enum>>(a) & static_cast<std::underlying_type_t<Enum>>(b)); \
	}                                                                                                                       \
	constexpr Enum& operator|=(Enum& a, Enum b) { return a = a | b; }                                                       \
	constexpr bool hasFlag(Enum value, Enum flag) { return (static_cast<std::underlying_type_t<Enum>>(value & flag)) != 0; }

	// --- Format ---

	enum class Format : uint8_t {
		Unknown = 0,
		R8_UNorm, R8G8_UNorm,
		R8G8B8A8_UNorm, R8G8B8A8_SRGB, B8G8R8A8_UNorm, B8G8R8A8_SRGB,
		R16G16B16A16_Float,
		R32_Float, R32G32_Float, R32G32B32_Float, R32G32B32A32_Float,
		R32_UInt, R32_SInt,
		D32_Float, D24_UNorm_S8_UInt,
		// Yer tutucular: yalnızca GraphicsPipelineDesc'te. Swapchain'in formatı grafik API'sine göre değişir (ör. GL'de
		// RGBA8, Vulkan'da çoğunlukla BGRA8); swapchain'e çizen pipeline'lar bunları kullanır, Device pipeline'ı kurarken
		// (API değişince de yeniden) o anki swapchain formatını koyar. Texture formatı olamazlar.
		SwapchainColor, SwapchainDepth
	};

	constexpr bool isSwapchainPlaceholder(Format format) { return format == Format::SwapchainColor || format == Format::SwapchainDepth; }

	// Bir pikselin bayt cinsinden boyutu (sıkıştırılmamış formatlar).
	constexpr uint32_t getFormatSize(Format format) {
		switch (format) {
		case Format::R8_UNorm:            return 1;
		case Format::R8G8_UNorm:          return 2;
		case Format::R8G8B8A8_UNorm:
		case Format::R8G8B8A8_SRGB:
		case Format::B8G8R8A8_UNorm:
		case Format::B8G8R8A8_SRGB:       return 4;
		case Format::R16G16B16A16_Float:  return 8;
		case Format::R32_Float:
		case Format::R32_UInt:
		case Format::R32_SInt:            return 4;
		case Format::R32G32_Float:        return 8;
		case Format::R32G32B32_Float:     return 12;
		case Format::R32G32B32A32_Float:  return 16;
		case Format::D32_Float:
		case Format::D24_UNorm_S8_UInt:   return 4;
		case Format::SwapchainColor:
		case Format::SwapchainDepth:
		case Format::Unknown:             break;
		}
		return 0;
	}

	constexpr bool isDepthFormat(Format format) {
		return format == Format::D32_Float || format == Format::D24_UNorm_S8_UInt || format == Format::SwapchainDepth;
	}
	constexpr bool hasStencil(Format format) { return format == Format::D24_UNorm_S8_UInt; }
	// sRGB formatları: örneklerken sRGB -> linear çözülür, render target'a yazarken linear -> sRGB kodlanır.
	// Tamsayı formatlar (ör. editörün entity kimlik hedefi): temizleme değeri ve okuma tamsayı olarak yorumlanır.
	constexpr bool isIntegerFormat(Format format) { return format == Format::R32_UInt || format == Format::R32_SInt; }
	constexpr bool isSRGBFormat(Format format) { return format == Format::R8G8B8A8_SRGB || format == Format::B8G8R8A8_SRGB; }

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
	CATALYST_RHI_FLAG_OPERATORS(BufferUsage)

	enum class MemoryType : uint8_t {
		GPUOnly,	// statik veri: oluştururken (initialData) bir kez yazılır
		Upload,		// CPU sık yazar (ör. her frame kamera verisi). Yazılan bölge GPU'da hâlâ okunuyor olabilir:
					// frame başına değişen veride frame yuvası (Device::getFrameIndex) başına ayrı buffer kullan.
		Readback	// GPU yazar, CPU okur (Faz 7: mouse picking)
	};

	// Cihaz yeniden oluşturulduğunda kaynağın içeriği nereden gelir?
	enum class RecreatePolicy : uint8_t {
		RetainInitialData,	// initialData'nın (ve sonraki update'lerin) CPU kopyası tutulur ve yeniden yüklenir
		OwnerReuploads		// kopya tutulmaz; sahibi GraphicsDeviceRecreated olayında veriyi yeniden yazar (dinamik veri)
	};

	struct BufferDesc {
		uint64_t size = 0;
		BufferUsage usage = BufferUsage::None;
		MemoryType memory = MemoryType::GPUOnly;
		RecreatePolicy recreatePolicy = RecreatePolicy::RetainInitialData;
		std::string debugName;
	};

	// GPUOnly buffer ve texture güncellemeleri (Device::updateBuffer/updateTexture, oluştururken verilen veri) frame'in
	// çizimlerinden önce uygulanır: Vulkan/D3D12'de kopyalar render pass içinde yapılamaz, bu yüzden bir frame içinde
	// yapılan güncellemeyi o frame'in bütün çizimleri görür (aynı frame'de önceki değeri okumak isteyen çizim olmamalı).

	enum class IndexType : uint8_t { U16, U32 };

	// --- Texture ---

	enum class TextureUsage : uint32_t {
		None                   = 0,
		Sampled                = CATALYST_BIT(0),	// shader'da okunur (Texture2D)
		ColorAttachment        = CATALYST_BIT(1),	// render target
		DepthStencilAttachment = CATALYST_BIT(2),
	};
	CATALYST_RHI_FLAG_OPERATORS(TextureUsage)

	// Mip zincirinin tam uzunluğu: en büyük kenar 1 piksele inene kadar.
	constexpr uint32_t calculateMipLevels(uint32_t width, uint32_t height) {
		uint32_t size = width > height ? width : height;
		uint32_t levels = 1;
		while (size > 1) {
			size >>= 1;
			++levels;
		}
		return levels;
	}

	// Şimdilik yalnızca 2D texture. Küp haritalar ve diziler ilk kullanıcılarıyla (Faz 10: skybox, gölge kaskatları) gelir.
	struct TextureDesc {
		uint32_t width = 1;
		uint32_t height = 1;
		// 1: yalnızca ana seviye. 0: tam zincir (calculateMipLevels). Başlangıç verisi mip 0'dır; diğer seviyeler
		// ondan GPU'da üretilir.
		uint32_t mipLevels = 1;
		Format format = Format::R8G8B8A8_UNorm;
		TextureUsage usage = TextureUsage::Sampled;
		// Render target'larda içerik her frame yeniden çizildiği için bir şey tutulmaz (veri verilmez).
		RecreatePolicy recreatePolicy = RecreatePolicy::RetainInitialData;
		std::string debugName;
	};

	// Texture'ın bir mip seviyesindeki dikdörtgen bölge (sol üst köşeden). Genişlik/yükseklik 0 = seviyenin tamamı.
	struct TextureRegion {
		uint32_t x = 0, y = 0;
		uint32_t width = 0, height = 0;
	};

	// Bölgeyi çözer (0 = seviyenin tamamı) ve sınırları denetler. Mip seviyesi yoksa ya da bölge taşıyorsa false.
	constexpr bool resolveTextureRegion(const TextureDesc& desc, uint32_t mipLevel, TextureRegion& region) {
		if (mipLevel >= desc.mipLevels)
			return false;
		const uint32_t mipWidth = (desc.width >> mipLevel) > 0 ? (desc.width >> mipLevel) : 1;
		const uint32_t mipHeight = (desc.height >> mipLevel) > 0 ? (desc.height >> mipLevel) : 1;
		if (region.width == 0 || region.height == 0)
			region = { 0, 0, mipWidth, mipHeight };
		return region.x + region.width <= mipWidth && region.y + region.height <= mipHeight;
	}

	// --- Sampler ---

	enum class Filter : uint8_t { Nearest, Linear };
	enum class AddressMode : uint8_t { Repeat, MirroredRepeat, ClampToEdge, ClampToBorder };

	struct SamplerDesc {
		Filter minFilter = Filter::Linear;
		Filter magFilter = Filter::Linear;
		Filter mipFilter = Filter::Linear;
		AddressMode addressU = AddressMode::Repeat;
		AddressMode addressV = AddressMode::Repeat;
		AddressMode addressW = AddressMode::Repeat;
		float maxAnisotropy = 1.0f;		// > 1: anizotropik filtreleme (cihazın sınırına kırpılır)
		float mipLodBias = 0.0f;
		float minLod = 0.0f;
		float maxLod = 1000.0f;
		std::string debugName;
	};

	// --- Shader ---

	enum class ShaderStage : uint32_t {
		None     = 0,
		Vertex   = CATALYST_BIT(0),
		Fragment = CATALYST_BIT(1),
	};
	CATALYST_RHI_FLAG_OPERATORS(ShaderStage)

	// Tek bir HLSL dosyasındaki vertex + fragment (pixel) shader. Kaynak dosya değişince otomatik yeniden derlenir
	// ve onu kullanan pipeline'lar yeniden oluşturulur (hot reload).
	struct ShaderDesc {
		std::string path;				// sanal yol olabilir: "engine://shaders/Lit.hlsl"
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
		// Pipeline'ın kullanılacağı render pass'in hedef formatları (Vulkan dynamic rendering bunları ister).
		std::vector<Format> colorFormats;		// swapchain için Format::SwapchainColor
		Format depthFormat = Format::Unknown;	// swapchain için Format::SwapchainDepth; Unknown = depth yok
		std::string debugName;
	};

	// --- Resource set (Vulkan descriptor set / D3D12 descriptor table karşılığı) ---
	// `binding` HLSL'deki register numarasıdır; set ise space: `register(b0, space1)`, `register(t2, space1)`.

	struct BufferBinding {
		uint32_t binding = 0;	// bN
		BufferHandle buffer;
		uint64_t offset = 0;
		uint64_t size = 0;	// 0 = buffer'ın tamamı
	};

	struct TextureBinding {
		uint32_t binding = 0;	// tN
		TextureHandle texture;
	};

	struct SamplerBinding {
		uint32_t binding = 0;	// sN
		SamplerHandle sampler;
	};

	// Bağlanan kaynaklar desc'te handle olarak durur: içerikleri değişebilir ama başka bir texture'a geçmek için
	// yeni bir ResourceSet oluşturulur (Vulkan'da descriptor set yazımı pahalıdır, frame içinde değiştirilmez).
	struct ResourceSetDesc {
		std::vector<BufferBinding> buffers;
		std::vector<TextureBinding> textures;
		std::vector<SamplerBinding> samplers;
		std::string debugName;
	};

	// --- Rendering ---

	enum class LoadOp : uint8_t { Load, Clear, DontCare };
	enum class StoreOp : uint8_t { Store, DontCare };

	struct ClearColor { float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f; };

	struct ColorAttachment {
		TextureHandle texture;	// geçersiz = swapchain'in arka tamponu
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
	// Ya swapchain'e ya da texture'lara çizilir; ikisi bir pass'te karıştırılamaz. Bütün hedefler aynı boyutta olmalı.
	// Koordinatlar her hedefte sol üstten: render target'ın 0. satırı görüntünün üstüdür ve örneklerken v = 0'a düşer.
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
		// API doğrulaması (Vulkan validation katmanı) açık: hataları yakalar ama CPU'yu belirgin yavaşlatır. Debug'da
		// varsayılan; performans ölçerken kapatılır (CATALYST_VULKAN_VALIDATION=0). Pencere başlığında görünür.
		bool validation = false;
	};

	// Shader'ın derlenme durumu (debug UI'daki shader listesi için).
	struct ShaderStatus {
		ShaderHandle handle;
		std::string name;		// debugName, yoksa yol
		std::string path;
		bool compiled = false;
		std::string lastError;	// son derleme hatası (başarılıysa boş)
	};
}
