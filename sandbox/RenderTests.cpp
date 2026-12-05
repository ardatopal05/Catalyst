#include "RenderTests.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_WINDOWS_UTF8
#include <stb/stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <string_view>

using namespace Catalyst;

namespace {
	// Görüntü boyutu küçük tutulur: referanslar depoda.
	constexpr uint32_t Width = 384, Height = 216;
	constexpr size_t ImageBytes = static_cast<size_t>(Width) * Height * 4;

	// Tolerans: farklı sürücüler/API'ler aynı sahneyi birkaç birim farkla çizebilir (mip üretimi, rasterleştirme
	// kenarları). Bir pikselin RGB kanallarından en büyük farkı PixelThreshold'u aşarsa piksel "farklı" sayılır.
	constexpr uint32_t PixelThreshold = 24;
	constexpr double MaxDifferentRatio = 0.005;		// farklı piksellerin oranı en fazla %0.5
	constexpr double MaxMeanDifference = 1.5;		// bütün pikseller üzerinden ortalama kanal farkı (0-255)

	std::filesystem::path outputDirectory(GraphicsAPI api) {
		return FileSystem::resolve("project://Library/RenderTests") / toString(api);
	}

	// Faz 4 referanslarındaki renkler linear yazılmıştı; materyaller artık renk seçicideki (sRGB) değeri saklar.
	Vector4 srgbColor(float r, float g, float b) {
		const auto convert = [](float value) { return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f; };
		return { convert(r), convert(g), convert(b), 1.0f };
	}

	std::filesystem::path referencePath(std::string_view scene) {
		return FileSystem::resolve("project://render-tests") / std::format("{}.png", scene);
	}

	bool writePng(const std::filesystem::path& path, const std::vector<uint8_t>& pixels) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		const std::u8string utf8 = path.u8string();
		return stbi_write_png(reinterpret_cast<const char*>(utf8.c_str()), static_cast<int>(Width), static_cast<int>(Height), 4,
			pixels.data(), static_cast<int>(Width * 4)) != 0;
	}

	// Tekdüze olması gereken görüntüde (beyaz fırın) bir kanalın arka plandan en fazla farkı: titreşim (±1) + yuvarlama +
	// metal olmayan yüzeylerin çok saçılmada kalan küçük fazlası (~%1).
	constexpr uint32_t MaxUniformDifference = 4;

	struct Difference {
		uint32_t maxDifference = 0;
		double meanDifference = 0.0;
		double differentRatio = 0.0;
		std::vector<uint8_t> image;	// farklar: gri (x4), eşiği aşanlar kırmızı
	};

	Difference compareImages(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
		Difference result;
		result.image.resize(ImageBytes);
		uint64_t sum = 0, different = 0;
		for (size_t i = 0; i < ImageBytes; i += 4) {
			uint32_t difference = 0;
			for (size_t c = 0; c < 3; ++c)
				difference = std::max<uint32_t>(difference, static_cast<uint32_t>(std::abs(static_cast<int>(a[i + c]) - static_cast<int>(b[i + c]))));
			result.maxDifference = std::max(result.maxDifference, difference);
			sum += difference;
			const bool over = difference > PixelThreshold;
			different += over ? 1 : 0;
			const auto gray = static_cast<uint8_t>(std::min(difference * 4u, 255u));
			result.image[i + 0] = over ? 255 : gray;
			result.image[i + 1] = over ? 0 : gray;
			result.image[i + 2] = over ? 0 : gray;
			result.image[i + 3] = 255;
		}
		const double pixels = static_cast<double>(ImageBytes / 4);
		result.meanDifference = static_cast<double>(sum) / pixels;
		result.differentRatio = static_cast<double>(different) / pixels;
		return result;
	}
}

// --- Sahneler ---

namespace {
	// Gökyüzü testi için HDR panorama (equirectangular, linear): ufukta sıcak, tepede mavi gökyüzü, gri yer ve gökyüzünde
	// parlak bir ışık kaynağı (yansımalarda ve yayılan ışıkta yönü görünsün).
	Image createTestPanorama() {
		constexpr uint32_t PanoramaWidth = 512, PanoramaHeight = 256;
		constexpr float Pi = 3.14159265f;
		Image image;
		image.width = PanoramaWidth;
		image.height = PanoramaHeight;
		image.format = ImageFormat::RGBA32F;
		image.pixels.resize(static_cast<size_t>(PanoramaWidth) * PanoramaHeight * 16);
		auto* pixels = reinterpret_cast<float*>(image.pixels.data());
		const glm::vec3 light = glm::normalize(glm::vec3(0.0f, 0.5f, 1.0f));
		for (uint32_t y = 0; y < PanoramaHeight; ++y) {
			const float elevation = (0.5f - (static_cast<float>(y) + 0.5f) / PanoramaHeight) * Pi;
			for (uint32_t x = 0; x < PanoramaWidth; ++x) {
				const float azimuth = ((static_cast<float>(x) + 0.5f) / PanoramaWidth - 0.5f) * 2.0f * Pi;
				const glm::vec3 direction(std::cos(elevation) * std::cos(azimuth), std::sin(elevation), std::cos(elevation) * std::sin(azimuth));
				glm::vec3 color;
				if (elevation > 0.0f) {
					const float t = std::sqrt(std::sin(elevation));
					color = glm::mix(glm::vec3(1.0f, 0.82f, 0.62f) * 0.9f, glm::vec3(0.22f, 0.42f, 0.9f) * 0.6f, t);
				}
				else {
					color = glm::vec3(0.24f, 0.22f, 0.2f) * 0.5f;
				}
				const float angle = std::acos(std::clamp(glm::dot(direction, light), -1.0f, 1.0f));
				color += glm::vec3(1.0f, 0.95f, 0.85f) * (60.0f * std::exp(-angle * angle / (2.0f * 0.06f * 0.06f)));
				float* pixel = pixels + (static_cast<size_t>(y) * PanoramaWidth + x) * 4;
				pixel[0] = color.r;
				pixel[1] = color.g;
				pixel[2] = color.b;
				pixel[3] = 1.0f;
			}
		}
		return image;
	}

	// Güneşi gökyüzünde verilen yükseklikte (derece) ve yatay açıda (derece; 0 = -Z, kameranın baktığı yön) konumlar.
	void placeSun(Scene& scene, float elevation, float azimuth) {
		const float e = glm::radians(elevation);
		const float a = glm::radians(azimuth);
		const Vector3 towardSun(std::cos(e) * std::sin(a), std::sin(e), -std::cos(e) * std::cos(a));
		scene.findByName("Güneş").getTransform().rotation = Quaternion::lookRotation(-towardSun);
	}
}

// Sahneler sabittir: zaman, pencere boyutu ya da kullanıcı ayarına bağlı hiçbir şey yok. Işık ve ortam Faz 4'teki
// referanslarla aynı (directional ışık yönü (-0.35, -1, -0.45), varsayılan ortam ve kamera ayarları).
struct RenderTestLayer::TestCase {
	const char* name;
	Vector3 cameraPosition;
	Vector3 cameraTarget;
	bool wireframe = false;
	void (*build)(RenderTestLayer& layer, Scene& scene) = nullptr;
	void (*debugShapes)() = nullptr;	// her çizimden önce (DebugDraw frame sonunda temizlenir)
	const char* debugTexture = nullptr;	// RenderView::debugTexture: son görüntü yerine graph'taki bir ara texture
	const char* sameAs = nullptr;		// çıktısı (aynı API'de) bu sahneninkiyle de aynı olmalı
	bool uniform = false;				// bütün görüntü sol üst köşedeki renkle aynı olmalı (beyaz fırın testi)
	bool shadowCascades = false;		// SceneRenderSettings::showShadowCascades
};

RenderTestLayer::RenderTestLayer(bool updateReferences) : Layer("RenderTestLayer"), m_updateReferences(updateReferences) {}

bool RenderTestLayer::isRequested(const ApplicationCommandLineArgs& args, bool& updateReferences) {
	bool requested = false;
	updateReferences = false;
	for (int i = 1; i < args.count; ++i) {
		const std::string_view argument = args[i] ? args[i] : "";
		requested |= argument == "--render-tests";
		updateReferences |= argument == "--update-references";
	}
	return requested;
}

void RenderTestLayer::onAttach() {
	Application& app = Application::get();
	RHI::Device& device = app.getGraphicsDevice();

	// Önce başlangıç API'si, sonra desteklenen diğerleri (çalışırken geçilerek).
	m_apis.push_back(app.getGraphicsAPI());
	for (GraphicsAPI api : { GraphicsAPI::OpenGL, GraphicsAPI::Vulkan })
		if (api != m_apis.front() && RHI::Device::isSupported(api))
			m_apis.push_back(api);
	m_results.resize(m_apis.size());

	AssetManager& assets = app.getAssetManager();
	m_renderer = std::make_unique<SceneRenderer>(device, assets);
	m_displayTarget = RenderTarget({ .colorFormat = RHI::Format::R8G8B8A8_UNorm, .depthFormat = RHI::Format::Unknown, .name = "RenderTest.Display" });
	m_displayTarget.resize(device, Width, Height);
	for (size_t i = 0; i < testCases().size(); ++i) {
		m_readbacks.push_back(device.createBuffer({
			.size = ImageBytes,
			.usage = RHI::BufferUsage::CopyDst,
			.memory = RHI::MemoryType::Readback,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
			.debugName = std::format("RenderTest.Readback.{}", testCases()[i].name),
		}));
	}

	// Testlerin kendi (kodda oluşturulan, kaydedilmeyen) asset'leri: Faz 4'teki referanslarla aynı geometri ve değerler.
	m_plane = Mesh(assets.createMesh(Primitives::plane(24.0f, 1, 12.0f), "RenderTest.Plane"));
	m_bigPlane = Mesh(assets.createMesh(Primitives::plane(80.0f, 1, 80.0f), "RenderTest.BigPlane"));
	m_quad = Mesh(assets.createMesh(Primitives::plane(2.0f, 1, 1.0f), "RenderTest.Quad"));
	m_cube = Mesh::primitive(PrimitiveType::Cube);
	m_sphere = Mesh::primitive(PrimitiveType::Sphere);
	m_capsule = Mesh(assets.createMesh(Primitives::capsule(0.35f, 1.4f), "RenderTest.Capsule"));
	const UUID checker = assets.createTexture(Image::createCheckerboard(256, 2, { 190, 190, 190, 255 }, { 140, 140, 140, 255 }), true, "RenderTest.Checker");
	m_checker = Texture(assets.createTexture(Image::createCheckerboard(64, 4, { 255, 210, 60, 255 }, { 40, 40, 40, 255 }), true, "RenderTest.UIChecker"));
	m_panorama = Texture(assets.createTexture(createTestPanorama(), false, "RenderTest.Panorama"));

	const auto material = [&](const char* name, std::initializer_list<std::pair<const char*, Vector4>> parameters, UUID albedo = UUID::invalid()) {
		MaterialDefinition definition;
		for (const auto& [parameter, value] : parameters)
			definition.parameters[parameter] = value;
		if (albedo.isValid())
			definition.textures["AlbedoMap"] = albedo;
		return Material(assets.createMaterial(definition, name));
	};
	m_ground = material("Ground", { { "Roughness", Vector4(0.6f, 0, 0, 0) } }, checker);
	m_fineGround = material("FineGround", { { "Roughness", Vector4(1.0f, 0, 0, 0) } }, checker);
	m_red = material("Red", { { "BaseColor", srgbColor(0.75f, 0.12f, 0.08f) }, { "Roughness", Vector4(0.5f, 0, 0, 0) } });
	m_blue = material("Blue", { { "BaseColor", srgbColor(0.08f, 0.25f, 0.8f) }, { "Roughness", Vector4(0.3f, 0, 0, 0) } });
	m_green = material("Green", { { "BaseColor", srgbColor(0.15f, 0.6f, 0.2f) }, { "Roughness", Vector4(0.5f, 0, 0, 0) } });
	m_missing = material("Missing", { { "Roughness", Vector4(0.6f, 0, 0, 0) } }, BuiltinAssets::MissingTexture);
	{
		// Kesik saydam, iki taraflı çit: damalı texture'ın yarısı tamamen saydam (gölgesi de delikli olmalı).
		MaterialDefinition fence;
		fence.parameters["BaseColor"] = srgbColor(0.85f, 0.7f, 0.45f);
		fence.parameters["Roughness"] = Vector4(0.7f, 0, 0, 0);
		fence.textures["AlbedoMap"] = assets.createTexture(Image::createCheckerboard(64, 6, { 255, 255, 255, 255 }, { 255, 255, 255, 0 }), true,
			"RenderTest.FenceMask");
		fence.alphaMode = AlphaMode::Mask;
		fence.doubleSided = true;
		m_fence = Material(assets.createMaterial(fence, "Fence"));
	}
	{
		// Saydam (harmanlanan) cam: sis saydamlara kendi shader'larında uygulanır.
		MaterialDefinition glass;
		glass.parameters["BaseColor"] = Vector4(0.85f, 0.95f, 1.0f, 0.35f);
		glass.parameters["Roughness"] = Vector4(0.1f, 0, 0, 0);
		glass.alphaMode = AlphaMode::Blend;
		m_glass = Material(assets.createMaterial(glass, "Glass"));
	}
	// PBR ızgarası: satırlar metal olmayan, metal (altın), beyaz metal olmayan, beyaz metal; sütunlar pürüzlülük 0 .. 1.
	const Vector4 gold = srgbColor(1.0f, 0.78f, 0.34f);
	const Vector4 white(1.0f, 1.0f, 1.0f, 1.0f);
	for (uint32_t i = 0; i < PbrColumns; ++i) {
		const Vector4 roughness(static_cast<float>(i) / static_cast<float>(PbrColumns - 1), 0, 0, 0);
		m_pbrGrid[0][i] = material("Pbr.Dielectric", { { "BaseColor", srgbColor(0.7f, 0.08f, 0.06f) }, { "Roughness", roughness } });
		m_pbrGrid[1][i] = material("Pbr.Metal", { { "BaseColor", gold }, { "Metallic", Vector4(1.0f, 0, 0, 0) }, { "Roughness", roughness } });
		m_pbrGrid[2][i] = material("Pbr.WhiteDielectric", { { "BaseColor", white }, { "Roughness", roughness } });
		m_pbrGrid[3][i] = material("Pbr.WhiteMetal", { { "BaseColor", white }, { "Metallic", Vector4(1.0f, 0, 0, 0) }, { "Roughness", roughness } });
	}

	m_lantern = assets.findByPath("models/Lantern/Lantern.glb");
	if (!m_lantern.isValid())
		CATALYST_ERROR("Render testleri: Lantern bulunamadı (sandbox/assets/models/Lantern/Lantern.glb).");
	m_worm = assets.findByPath("models/Worm/Worm.gltf");
	if (!m_worm.isValid())
		CATALYST_ERROR("Render testleri: Worm bulunamadı (sandbox/assets/models/Worm/Worm.gltf).");
	buildScenes();
	// Her şey yüklensin: testler ilk frame'den itibaren tam sahneyi çizer (arayüz yazılarının hazır yazı tipi dahil).
	assets.getFont(BuiltinAssets::DefaultFont);
	assets.waitForLoads();

	CATALYST_INFO("Render testleri: {0} sahne, {1}x{2}, API'ler: {3}{4}{5}", testCases().size(), Width, Height, toString(m_apis.front()),
		m_apis.size() > 1 ? " -> " : "", m_apis.size() > 1 ? toString(m_apis[1]) : "");
}

void RenderTestLayer::onDetach() {
	RHI::Device& device = Application::get().getGraphicsDevice();
	for (auto& scene : m_scenes)
		scene.reset();
	for (RHI::BufferHandle buffer : m_readbacks)
		device.destroyBuffer(buffer);
	m_displayTarget.destroy(device);
	m_renderer.reset();
}

void RenderTestLayer::onEvent(Event& event) {
	if (event.getEventType() != EventType::GraphicsDeviceRecreated)
		return;
	// Yeni API'de baştan (asset'leri asset yöneticisi yeniden yükledi).
	m_sceneIndex = 0;
	m_phase = Phase::Render;
}

void RenderTestLayer::addPbrGrid(Scene& scene, uint32_t firstRow) {
	scene.findByName("Kamera").getComponent<Camera>()->fieldOfView = 30.0f;	// dar açı: kenardaki küreler uzamasın
	for (uint32_t row = 0; row < 2; ++row) {
		for (uint32_t column = 0; column < PbrColumns; ++column) {
			const Vector3 position((static_cast<float>(column) - 0.5f * static_cast<float>(PbrColumns - 1)) * 1.15f, row == 0 ? 0.62f : -0.62f, 0.0f);
			addShape(scene, m_sphere, m_pbrGrid[firstRow + row][column], position);
		}
	}
}

// Gölge sahnesi: zemin, temas eden ve havada duran nesneler, ince direk, kesik saydam çit, skin'li model ve kaskatları
// sınamak için uzağa dizilmiş küpler.
void RenderTestLayer::addShadowShowcase(Scene& scene) {
	addShape(scene, m_bigPlane, m_ground, Vector3::zero);
	addShape(scene, m_cube, m_red, { -1.6f, 0.5f, 0.0f });
	addShape(scene, m_sphere, m_blue, { 1.4f, 0.5f, 0.6f });
	addShape(scene, m_capsule, m_green, { 0.0f, 0.7f, -1.6f });
	Transform& pole = addShape(scene, m_cube, m_red, { 2.6f, 1.2f, -1.2f }).getTransform();
	pole.scale = { 0.08f, 2.4f, 0.08f };
	Transform& slab = addShape(scene, m_cube, m_blue, { -2.9f, 1.2f, -2.0f }).getTransform();
	slab.scale = { 1.2f, 0.08f, 1.2f };
	// Çit güneşe dönük (gölgesi geniş ve delikli).
	addShape(scene, m_quad, m_fence, { 0.9f, 1.0f, -3.0f }).getTransform().rotation =
		Quaternion::angleAxis(55.0f, Vector3::up) * Quaternion::angleAxis(90.0f, Vector3::right);
	for (int i = 0; i < 6; ++i) {
		const float z = -6.0f - static_cast<float>(i * i) * 1.6f - static_cast<float>(i) * 3.0f;
		addShape(scene, m_cube, i % 2 == 0 ? m_red : m_green, { (i % 2 == 0 ? -2.5f : 2.5f), 0.5f, z });
	}
	AssetManager& assets = Application::get().getAssetManager();
	assets.getModel(m_worm);
	assets.waitForLoads();
	if (const Entity worm = instantiateModel(assets, scene, m_worm)) {
		worm.getTransform().position = { -0.4f, 0.0f, 1.3f };
		worm.getTransform().rotation = Quaternion::angleAxis(60.0f, Vector3::up);
	}
	scene.findByName("Güneş").getComponent<Light>()->shadows = true;
}

Entity RenderTestLayer::addShape(Scene& scene, const Mesh& mesh, const Material& material, const Vector3& position) {
	const Entity entity = scene.createEntity("Shape");
	entity.getTransform().position = position;
	MeshRenderer& renderer = entity.addComponent<MeshRenderer>();
	renderer.mesh = mesh;
	renderer.materials = { material };
	return entity;
}

const std::array<RenderTestLayer::TestCase, RenderTestLayer::SceneCount>& RenderTestLayer::testCases() {
	// Primitive'ler, materyaller, missing texture, eşit olmayan ölçek (debug görünümü testlerinde de).
	constexpr auto primitives = [](RenderTestLayer& layer, Scene& scene) {
		layer.addShape(scene, layer.m_plane, layer.m_ground, Vector3::zero);
		layer.addShape(scene, layer.m_cube, layer.m_red, { -2.6f, 0.5f, 0.4f });
		layer.addShape(scene, layer.m_sphere, layer.m_blue, { 2.5f, 0.5f, 0.6f });
		layer.addShape(scene, layer.m_capsule, layer.m_green, { -1.4f, 0.7f, -2.2f });
		Transform& squashed = layer.addShape(scene, layer.m_cube, layer.m_missing, { 1.6f, 0.4f, -2.4f }).getTransform();
		squashed.rotation = Quaternion::angleAxis(30.0f, Vector3::up);
		squashed.scale = { 1.6f, 0.8f, 0.8f };
	};
	// Aynı sahne, bütün ışıklar (güneş, ortam, arka plan) 8 kat (3 EV) karanlık: otomatik pozlama eski parlaklığa getirir.
	constexpr auto darkPrimitives = [](RenderTestLayer& layer, Scene& scene) {
		primitives(layer, scene);
		constexpr float Scale = 1.0f / 8.0f;
		scene.findByName("Güneş").getComponent<Light>()->intensity *= Scale;
		Environment& environment = scene.getEnvironment();
		environment.ambientIntensity *= Scale;
		environment.autoExposureMax = 4.0f;
		Camera& camera = *scene.findByName("Kamera").getComponent<Camera>();
		const Color linear = camera.backgroundColor.toLinear();
		const auto encode = [](float value) { return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f; };
		camera.backgroundColor = Color(encode(linear.r * Scale), encode(linear.g * Scale), encode(linear.b * Scale));
	};
	// Gece: spot ve point ışık, gölgeleriyle (gölge atlası; point'te küpün altı yüzü), zeminde ve duvarda.
	constexpr auto localLights = [](RenderTestLayer& layer, Scene& scene) {
		scene.destroy(scene.findByName("Güneş"));
		Environment& environment = scene.getEnvironment();
		environment.ambientIntensity = 0.05f;
		environment.exposureMode = ExposureMode::Fixed;
		environment.exposure = 0.5f;
		scene.findByName("Kamera").getComponent<Camera>()->backgroundColor = Color(0.02f, 0.02f, 0.03f);
		layer.addShape(scene, layer.m_plane, layer.m_ground, Vector3::zero);
		layer.addShape(scene, layer.m_plane, layer.m_ground, { 0.0f, 0.0f, -2.5f }).getTransform().rotation = Quaternion::angleAxis(90.0f, Vector3::right);
		layer.addShape(scene, layer.m_cube, layer.m_red, { -1.5f, 0.5f, -0.9f });
		layer.addShape(scene, layer.m_capsule, layer.m_green, { -2.6f, 0.7f, 0.2f });
		layer.addShape(scene, layer.m_sphere, layer.m_blue, { 2.5f, 0.5f, 0.6f });
		Transform& block = layer.addShape(scene, layer.m_cube, layer.m_green, { 0.9f, 0.35f, -1.2f }).getTransform();
		block.scale = { 0.7f, 0.7f, 0.7f };
		block.rotation = Quaternion::angleAxis(25.0f, Vector3::up);
		Transform& pole = layer.addShape(scene, layer.m_cube, layer.m_red, { 1.6f, 0.9f, 1.3f }).getTransform();
		pole.scale = { 0.08f, 1.8f, 0.08f };

		const Entity spot = scene.createEntity("Spot");
		spot.getTransform().position = { -1.0f, 3.4f, 1.6f };
		spot.getTransform().lookAt({ -1.7f, 0.0f, -1.2f });
		Light& spotLight = spot.addComponent<Light>();
		spotLight.type = LightType::Spot;
		spotLight.color = { 1.0f, 0.85f, 0.6f };
		spotLight.intensity = 8.0f;
		spotLight.range = 9.0f;
		spotLight.spotAngle = 55.0f;
		const Entity point = scene.createEntity("Nokta");
		point.getTransform().position = { 1.7f, 1.2f, -0.1f };
		Light& pointLight = point.addComponent<Light>();
		pointLight.type = LightType::Point;
		pointLight.color = { 0.55f, 0.75f, 1.0f };
		pointLight.intensity = 5.0f;
		pointLight.range = 7.0f;
	};
	static const std::array<TestCase, SceneCount> list = { {
		// glTF: texture'lar (sRGB/linear), normal map + tangent'lar, emissive, mip'ler; model hiyerarşisi (kök + pivot + mesh'ler)
		{ "lantern", { 2.0f, 1.7f, 2.6f }, { 0.0f, 1.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_plane, layer.m_ground, Vector3::zero);
			// ~2 birim boyunda, tabanı orijinde (sandbox'taki gibi).
			AssetManager& assets = Application::get().getAssetManager();
			assets.getModel(layer.m_lantern);
			assets.waitForLoads();
			const ModelAsset* model = assets.getModel(layer.m_lantern);
			if (!model)
				return;
			const AABB& bounds = model->bounds;
			const glm::vec3 size = bounds.max - bounds.min;
			const Entity root = scene.createEntity("Lantern");
			root.getTransform().scale = Vector3(2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f }));
			const Entity pivot = instantiateModel(assets, scene, layer.m_lantern, root);
			const glm::vec3 center = bounds.getCenter();
			pivot.getTransform().position = { -center.x, -bounds.min.y, -center.z };
		}, nullptr },
		// Primitive'ler, materyaller, missing texture, eşit olmayan ölçek, debug çizgileri (blend + depth testi)
		{ "primitives", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, primitives, [] {
			DebugDraw::grid({ 0.0f, 0.002f, 0.0f }, 24.0f, 1.0f, { 0.25f, 0.25f, 0.28f, 0.6f }, 4);
			DebugDraw::axes(Transform{}, 1.0f);
			DebugDraw::arrow({ 0.4f, 4.5f, 0.5f }, { -0.4f, 3.3f, -0.5f }, { 1.0f, 0.85f, 0.2f, 1.0f });
			DebugDraw::sphere({ 2.5f, 0.5f, 0.6f }, 0.7f, { 0.2f, 1.0f, 0.6f, 1.0f }, 24);
		} },
		// Yatık açıyla uzanan damalı zemin: mip üretimi ve anizotropik filtreleme
		{ "texture-filtering", { 0.0f, 0.6f, 6.0f }, { 0.0f, 0.0f, -10.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_bigPlane, layer.m_fineGround, Vector3::zero);
		}, nullptr },
		// GPU skinning: kemikleri bükülmüş skin'li model (eklem matrisleri, ikinci vertex buffer, set 2), yanında bağlama duruşu
		{ "skinned", { 3.2f, 1.6f, 2.2f }, { 0.0f, 1.0f, 0.3f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_plane, layer.m_ground, Vector3::zero);
			AssetManager& assets = Application::get().getAssetManager();
			assets.getModel(layer.m_worm);
			assets.waitForLoads();
			const Entity bent = instantiateModel(assets, scene, layer.m_worm);
			const Entity rest = instantiateModel(assets, scene, layer.m_worm);
			if (!bent || !rest)
				return;
			rest.getTransform().position = { 0.0f, 0.0f, -1.2f };
			const Entity bone0 = bent.findChild("Armature").findChild("Bone0");
			const Entity bone1 = bone0.findChild("Bone1");
			bone1.getTransform().rotation = Quaternion::angleAxis(50.0f, Vector3::right);
			bone1.findChild("Bone2").getTransform().rotation = Quaternion::angleAxis(-40.0f, Vector3::forward);
			bone0.getTransform().scale = { 1.4f, 1.0f, 1.4f };
		}, nullptr },
		// Render graph'ın debug görünümleri: reverse-Z derinlik (yakın beyaz, uzak siyah; Composite atılır) ve normaller
		// (yalnızca gösterilince çalışan pass).
		{ "debug-depth", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, primitives, nullptr, "SceneDepth" },
		{ "debug-normals", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, primitives, nullptr, "SceneNormals" },
		// Renk hattı: otomatik pozlama (histogram + uyum; testte anında) ve AgX. Karanlık sahne aynı görüntüye gelmeli.
		{ "exposure", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, primitives, nullptr },
		{ "exposure-dark", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, darkPrimitives, nullptr, nullptr, "exposure" },
		// Sabit pozlama (+0.5 EV) ve ACES ton eşleme.
		{ "tonemap-aces", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			primitives(layer, scene);
			Environment& environment = scene.getEnvironment();
			environment.exposureMode = ExposureMode::Fixed;
			environment.exposure = 0.5f;
			environment.toneMapping = ToneMapping::ACES;
		}, nullptr },
		// PBR: üstte metal olmayan kırmızı, altta altın; soldan sağa pürüzlülük 0 .. 1 (GGX, Fresnel, çok saçılma).
		{ "pbr", { 0.0f, 0.0f, 7.8f }, { 0.0f, 0.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addPbrGrid(scene, 0);
			scene.getEnvironment().ambientIntensity = 0.6f;
		}, nullptr },
		// Beyaz fırın: her yönden aynı ışık (ortam ışığı = arka plan), güneş yok. Enerji korunuyorsa beyaz küreler arka
		// plandan ayırt edilemez (çok saçılma düzeltmesi olmadan pürüzlü metaller kararır).
		{ "pbr-furnace", { 0.0f, 0.0f, 7.8f }, { 0.0f, 0.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addPbrGrid(scene, 2);
			scene.destroy(scene.findByName("Güneş"));
			Environment& environment = scene.getEnvironment();
			environment.ambientColor = Color(0.5f, 0.5f, 0.5f);
			environment.ambientIntensity = 1.0f;
			environment.exposureMode = ExposureMode::Fixed;
			scene.findByName("Kamera").getComponent<Camera>()->backgroundColor = Color(0.5f, 0.5f, 0.5f);
		}, nullptr, nullptr, nullptr, true },
		// Fiziksel gökyüzü: öğlen (mavi gökyüzü, ufukta açılan renk, beyaz güneş ışığı, gökyüzünden gelen ışık).
		{ "sky-noon", { 0.0f, 1.2f, 6.0f }, { 0.0f, 2.2f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_bigPlane, layer.m_ground, Vector3::zero);
			layer.addShape(scene, layer.m_cube, layer.m_red, { -2.0f, 0.5f, 0.0f });
			layer.addShape(scene, layer.m_sphere, layer.m_pbrGrid[1][1], { 0.0f, 0.5f, 0.5f });
			layer.addShape(scene, layer.m_sphere, layer.m_blue, { 2.0f, 0.5f, 0.0f });
			scene.getEnvironment().sky = SkyMode::Atmosphere;
			placeSun(scene, 55.0f, 140.0f);
		}, nullptr },
		// Gün batımı: güneş ufukta ve kameranın önünde (turuncu gökyüzü ve ışık, güneş diski).
		{ "sky-sunset", { 0.0f, 1.2f, 6.0f }, { 0.0f, 1.9f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_bigPlane, layer.m_ground, Vector3::zero);
			layer.addShape(scene, layer.m_cube, layer.m_red, { -2.0f, 0.5f, 0.0f });
			layer.addShape(scene, layer.m_sphere, layer.m_pbrGrid[1][1], { 0.0f, 0.5f, 0.5f });
			layer.addShape(scene, layer.m_sphere, layer.m_blue, { 2.0f, 0.5f, 0.0f });
			scene.getEnvironment().sky = SkyMode::Atmosphere;
			placeSun(scene, 4.0f, 12.0f);
		}, nullptr },
		// Gökyüzünden gelen ışık: PBR küreleri yalnızca gökyüzüyle (güneş arkada); pürüzlülük arttıkça yansıma bulanıklaşır.
		{ "sky-ibl", { 0.0f, 0.0f, 7.8f }, { 0.0f, 0.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addPbrGrid(scene, 0);
			scene.getEnvironment().sky = SkyMode::Atmosphere;
			placeSun(scene, 35.0f, 180.0f);
		}, nullptr },
		// HDR panorama: arka plan, yansımalar ve yayılan ışık ondan (güneş yok); dönüş ve parlaklık.
		{ "sky-texture", { 0.0f, 0.0f, 7.8f }, { 0.0f, 0.0f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addPbrGrid(scene, 0);
			scene.destroy(scene.findByName("Güneş"));
			Environment& environment = scene.getEnvironment();
			environment.sky = SkyMode::Texture;
			environment.skyTexture = layer.m_panorama;
			environment.skyRotation = 30.0f;
			environment.skyIntensity = 1.5f;
		}, nullptr },
		// Güneşin gölgesi (4 kaskat, yumuşak kenar): temas eden ve havada duran nesneler, ince direk, kesik saydam çitin delikli
		// gölgesi, skin'li model.
		{ "shadow-sun", { 0.0f, 3.2f, 7.5f }, { 0.0f, 0.6f, -1.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShadowShowcase(scene);
			placeSun(scene, 32.0f, 105.0f);
		}, nullptr },
		// Aynı sahne uzağa bakarak, kaskatlar renklendirilmiş (debug görünümü): yakından uzağa kırmızı, yeşil, mavi, sarı.
		{ "shadow-cascades", { 0.0f, 2.5f, 9.0f }, { 0.0f, 0.0f, -18.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShadowShowcase(scene);
			placeSun(scene, 32.0f, 105.0f);
		}, nullptr, nullptr, nullptr, false, true },
		// Gün batımında uzun gölgeler (ışık ufka yakın: kaydırma ve kaskatların uzunluğu).
		{ "shadow-sunset", { 0.0f, 1.6f, 6.5f }, { 0.0f, 0.8f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShadowShowcase(scene);
			scene.getEnvironment().sky = SkyMode::Atmosphere;
			placeSun(scene, 7.0f, 60.0f);
		}, nullptr },
		// Gece: spot ve point ışığın gölgeleri (gölge atlası; point'te küpün altı yüzü), zeminde ve duvarda.
		{ "shadow-local", { 0.0f, 2.4f, 6.0f }, { 0.0f, 0.8f, -0.5f }, false, localLights, nullptr },
		// Yükseklik sisi (analitik, ışık huzmeleri kapalı): uzaklaştıkça zemin ve küpler sise karışır, ufuk sisin içinde; saydam
		// küre (sisi kendi shader'ında alır) ve sisin üstüne çıkan direk.
		{ "fog-height", { 0.0f, 1.6f, 7.0f }, { 0.0f, 0.9f, -10.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShadowShowcase(scene);
			layer.addShape(scene, layer.m_sphere, layer.m_glass, { 0.6f, 0.9f, 3.2f });
			Transform& tower = layer.addShape(scene, layer.m_cube, layer.m_blue, { 3.5f, 4.0f, -14.0f }).getTransform();
			tower.scale = { 0.6f, 8.0f, 0.6f };
			Environment& environment = scene.getEnvironment();
			environment.sky = SkyMode::Atmosphere;
			environment.fog = true;
			environment.fogDensity = 0.05f;
			environment.fogHeight = 0.5f;
			environment.fogFalloff = 3.0f;
			environment.fogLightShafts = false;
			placeSun(scene, 25.0f, 140.0f);
		}, nullptr },
		// Hacimsel sis: güneş kameranın önünde ve alçakta, çitin deliklerinden ve nesnelerin arasından ışık huzmeleri; güneşe
		// doğru parlayan pus.
		{ "fog-shafts", { 0.0f, 1.5f, 7.5f }, { 0.0f, 1.3f, -3.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShadowShowcase(scene);
			layer.addShape(scene, layer.m_sphere, layer.m_glass, { 1.2f, 1.1f, 3.0f });
			Environment& environment = scene.getEnvironment();
			environment.sky = SkyMode::Atmosphere;
			environment.fog = true;
			environment.fogDensity = 0.06f;
			environment.fogHeight = 3.0f;
			environment.fogFalloff = 10.0f;
			environment.fogSunGlow = 0.8f;
			placeSun(scene, 16.0f, 10.0f);
		}, nullptr },
		// Gece sisi: spot ve point ışık sisi aydınlatır, nesnelerin gölgeleri sisin içinde (gölge atlası).
		{ "fog-local", { 0.0f, 2.4f, 6.0f }, { 0.0f, 0.8f, -0.5f }, false, [](RenderTestLayer& layer, Scene& scene) {
			localLights(layer, scene);
			Environment& environment = scene.getEnvironment();
			environment.fog = true;
			environment.fogDensity = 0.12f;
			environment.fogHeight = 4.0f;
			environment.fogSunGlow = 0.4f;
		}, nullptr },
		// Hava perspektifi: uzaktaki kuleler havanın rengine karışır (etki yakına getirilmiş), sis yok.
		{ "aerial-perspective", { 0.0f, 3.0f, 10.0f }, { 0.0f, 6.0f, -200.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_bigPlane, layer.m_ground, Vector3::zero);
			for (int i = 0; i < 6; ++i) {
				const float z = -15.0f - static_cast<float>(i * i) * 14.0f;
				Transform& tower = layer.addShape(scene, layer.m_cube, i % 2 == 0 ? layer.m_red : layer.m_green,
					{ (i % 2 == 0 ? -1.0f : 1.0f) * (4.0f + static_cast<float>(i) * 6.0f), 8.0f, z }).getTransform();
				tower.scale = { 4.0f, 16.0f, 4.0f };
			}
			Environment& environment = scene.getEnvironment();
			environment.sky = SkyMode::Atmosphere;
			environment.aerialPerspective = 150.0f;
			scene.findByName("Kamera").getComponent<Camera>()->farClip = 1000.0f;
			placeSun(scene, 20.0f, 60.0f);
		}, nullptr },
		// Wireframe (polygon mode line) ve çift taraflı olmayan materyallerin arka yüz kırpması
		{ "wireframe", { 0.0f, 1.4f, 3.2f }, { 0.0f, 0.6f, 0.0f }, true, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_sphere, layer.m_blue, { -0.8f, 0.6f, 0.0f });
			layer.addShape(scene, layer.m_capsule, layer.m_green, { 0.8f, 0.8f, 0.0f });
		}, nullptr },
		// Oyun arayüzü: ekran canvas'ı (ekrana göre ölçek, çapalar, pivot, döndürme, yuvarlak köşe, doluluk, MSDF yazı,
		// dış çizgi, kelime kaydırma, hizalama, Türkçe harfler) ve sahnenin derinliğiyle çizilen dünya canvas'ı (önündeki küp
		// bir kısmını örter).
		{ "ui", { 0.0f, 1.5f, 4.5f }, { 0.0f, 0.9f, 0.0f }, false, [](RenderTestLayer& layer, Scene& scene) {
			layer.addShape(scene, layer.m_plane, layer.m_ground, Vector3::zero);
			layer.addShape(scene, layer.m_cube, layer.m_blue, { -0.7f, 0.5f, 1.0f });

			const auto rect = [](Entity entity, Vector2 anchor, Vector2 pivot, Vector2 position, Vector2 size) -> RectTransform& {
				RectTransform& transform = entity.addComponent<RectTransform>();
				transform.setAnchors(anchor);
				transform.pivot = pivot;
				transform.position = position;
				transform.size = size;
				return transform;
			};
			const auto label = [&](Entity parent, const char* text, float fontSize) -> UIText& {
				const Entity entity = scene.createEntity("Yazı", parent);
				RectTransform& transform = entity.addComponent<RectTransform>();
				transform.setAnchors({ 0.0f, 0.0f }, { 1.0f, 1.0f });
				transform.size = { 0.0f, 0.0f };
				UIText& uiText = entity.addComponent<UIText>();
				uiText.text = text;
				uiText.fontSize = fontSize;
				uiText.alignment = TextAlignment::Center;
				uiText.verticalAlignment = TextVerticalAlignment::Middle;
				return uiText;
			};

			// Dünya canvas'ı: 2 x 1.1 birim pano.
			const Entity board = scene.createEntity("Pano");
			board.getTransform().position = { 0.3f, 1.2f, 0.0f };
			board.getTransform().rotation = Quaternion::angleAxis(-12.0f, Vector3::up);
			Canvas& boardCanvas = board.addComponent<Canvas>();
			boardCanvas.renderMode = CanvasRenderMode::WorldSpace;
			board.addComponent<RectTransform>().size = { 200.0f, 110.0f };
			UIImage& boardImage = board.addComponent<UIImage>();
			boardImage.color = { 0.08f, 0.1f, 0.18f, 0.9f };
			boardImage.cornerRadius = 14.0f;
			UIText& boardText = label(board, "Dünya\nCanvas'ı", 34.0f);
			boardText.color = { 1.0f, 0.85f, 0.3f, 1.0f };

			// Ekran canvas'ı: 768x432 için tasarlandı (çıktı 384x216: ölçek 0.5).
			const Entity hud = scene.createEntity("HUD");
			Canvas& canvas = hud.addComponent<Canvas>();
			canvas.referenceResolution = { 768.0f, 432.0f };
			hud.addComponent<RectTransform>();

			// Sol üst: yarı saydam panel, içinde dış çizgili yazı ve yarısı dolu can çubuğu.
			const Entity panel = scene.createEntity("Panel", hud);
			rect(panel, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 20.0f, 20.0f }, { 300.0f, 130.0f });
			UIImage& panelImage = panel.addComponent<UIImage>();
			panelImage.color = { 0.05f, 0.06f, 0.1f, 0.75f };
			panelImage.cornerRadius = 18.0f;
			const Entity score = scene.createEntity("Skor", panel);
			rect(score, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 18.0f, 12.0f }, { 270.0f, 56.0f });
			UIText& scoreText = score.addComponent<UIText>();
			scoreText.text = "Skor: 1250";
			scoreText.fontSize = 44.0f;
			scoreText.outlineWidth = 3.0f;
			scoreText.outlineColor = { 0.8f, 0.2f, 0.1f, 1.0f };
			const Entity barBack = scene.createEntity("Can", panel);
			rect(barBack, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 18.0f, 82.0f }, { 264.0f, 30.0f });
			UIImage& barBackImage = barBack.addComponent<UIImage>();
			barBackImage.color = { 0.25f, 0.25f, 0.28f, 1.0f };
			barBackImage.cornerRadius = 8.0f;
			const Entity bar = scene.createEntity("Dolu", barBack);
			rect(bar, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 264.0f, 30.0f });
			UIImage& barImage = bar.addComponent<UIImage>();
			barImage.color = { 0.2f, 0.85f, 0.35f, 1.0f };
			barImage.cornerRadius = 8.0f;
			barImage.fillAmount = 0.6f;

			// Sağ üst: döndürülmüş, resimli (sRGB texture) kare.
			const Entity icon = scene.createEntity("Simge", hud);
			RectTransform& iconRect = rect(icon, { 1.0f, 0.0f }, { 0.5f, 0.5f }, { -90.0f, 90.0f }, { 100.0f, 100.0f });
			iconRect.rotation = 20.0f;
			UIImage& iconImage = icon.addComponent<UIImage>();
			iconImage.texture = layer.m_checker;
			iconImage.cornerRadius = 12.0f;

			// Sağ kenar ortası: sağa hizalı, kaydırılan uzun yazı.
			const Entity note = scene.createEntity("Not", hud);
			rect(note, { 1.0f, 0.5f }, { 1.0f, 0.5f }, { -20.0f, 10.0f }, { 260.0f, 120.0f });
			UIText& noteText = note.addComponent<UIText>();
			noteText.text = "Uzun bir cümle kutuya sığmayınca alt satıra kayar.";
			noteText.fontSize = 26.0f;
			noteText.alignment = TextAlignment::Right;
			noteText.color = { 0.9f, 0.95f, 1.0f, 1.0f };
			noteText.outlineWidth = 2.0f;
			noteText.outlineColor = { 0.05f, 0.05f, 0.1f, 1.0f };

			// Alt orta: buton (UIImage + UIButton) ve yazısı.
			const Entity button = scene.createEntity("Buton", hud);
			rect(button, { 0.5f, 1.0f }, { 0.5f, 1.0f }, { 0.0f, -24.0f }, { 300.0f, 76.0f });
			UIImage& buttonImage = button.addComponent<UIImage>();
			buttonImage.color = { 0.16f, 0.42f, 0.85f, 1.0f };
			buttonImage.cornerRadius = 14.0f;
			button.addComponent<UIButton>();
			label(button, "Başla ĞÜŞİÖÇ", 34.0f);
		}, nullptr },
	} };
	return list;
}

void RenderTestLayer::buildScenes() {
	for (size_t i = 0; i < testCases().size(); ++i) {
		const TestCase& test = testCases()[i];
		auto scene = std::make_unique<Scene>(test.name);
		const Entity sun = scene->createEntity("Güneş");
		Light& light = sun.addComponent<Light>();
		light.type = LightType::Directional;
		light.color = { 1.0f, 0.97f, 0.92f };
		light.intensity = 2.5f;
		light.shadows = false;	// eski referanslar gölgesiz; gölge testleri açar
		sun.getTransform().rotation = Quaternion::lookRotation({ -0.35f, -1.0f, -0.45f });
		const Entity camera = scene->createEntity("Kamera");
		camera.addComponent<Camera>().primary = true;
		camera.getTransform().position = test.cameraPosition;
		camera.getTransform().lookAt(test.cameraTarget);
		// Referanslar tek renk arka planla (kameranın rengi, Environment::ambientColor); gökyüzü testleri kendisi seçer.
		scene->getEnvironment().sky = SkyMode::Color;
		test.build(*this, *scene);
		m_scenes[i] = std::move(scene);
	}
}

void RenderTestLayer::renderScene(size_t index, RHI::CommandList& commandList) {
	const TestCase& test = testCases()[index];
	Scene& scene = *m_scenes[index];
	m_renderer->getSettings().wireframe = test.wireframe;
	m_renderer->getSettings().showShadowCascades = test.shadowCascades;
	DebugDraw::clear();
	if (test.debugShapes)
		test.debugShapes();

	const Entity camera = SceneHost::findMainCamera(scene);
	RenderView view = RenderView::fromEntity(m_displayTarget, camera);
	view.name = "RenderTest";
	view.adaptExposure = false;	// tek kare: otomatik pozlama anında (sonuç belirli)
	view.debugTexture = test.debugTexture;
	m_renderer->render(commandList, scene, view);
	// Ekran arayüzü (canvas'ı olmayan sahnelerde bir şey çizmez).
	m_renderer->renderUI(commandList, scene, m_displayTarget.getColor(), { static_cast<float>(Width), static_cast<float>(Height) });
	commandList.copyTextureToBuffer(m_displayTarget.getColor(), 0, {}, m_readbacks[index]);
	// İlerleme ekranda da görünsün (aynı kamera, swapchain'e).
	Window& window = Application::get().getWindow();
	RenderView progress = RenderView::fromEntity(window.getFramebufferWidth(), window.getFramebufferHeight(), camera);
	progress.name = "RenderTest.Ekran";
	progress.adaptExposure = false;
	progress.debugTexture = test.debugTexture;
	m_renderer->render(commandList, scene, progress);
}

void RenderTestLayer::onUpdate(Timestep) {
	Application& app = Application::get();
	RHI::Device& device = app.getGraphicsDevice();
	switch (m_phase) {
	case Phase::Render:
		renderScene(m_sceneIndex, device.getCommandList());
		if (++m_sceneIndex == testCases().size())
			m_phase = Phase::Read;
		break;
	case Phase::Read:
		// Kopyaları içeren frame'ler GPU'da bitsin.
		device.waitIdle();
		readResults();
		if (++m_apiIndex < m_apis.size()) {
			m_phase = Phase::Switching;
			app.requestGraphicsAPI(m_apis[m_apiIndex]);
			break;
		}
		compareAcrossAPIs();
		CATALYST_INFO("Render testleri bitti: {0} karşılaştırma, {1} başarısız -> {2}", m_comparisons, m_failures, m_failures == 0 ? "GEÇTİ" : "BAŞARISIZ");
		s_exitCode = static_cast<int>(m_failures);
		m_phase = Phase::Done;
		app.close();
		break;
	case Phase::Switching:
	case Phase::Done:
		break;
	}
}

bool RenderTestLayer::report(const std::string& label, const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected,
	const std::filesystem::path& diffPath) {
	const Difference difference = compareImages(actual, expected);
	const bool passed = difference.differentRatio <= MaxDifferentRatio && difference.meanDifference <= MaxMeanDifference;
	++m_comparisons;
	if (!passed) {
		++m_failures;
		writePng(diffPath, difference.image);
	}
	const std::string message = std::format("[{}] {}: en büyük fark {}, ortalama {:.3f}, farklı piksel %{:.3f}", passed ? "GEÇTİ" : "BAŞARISIZ",
		label, difference.maxDifference, difference.meanDifference, difference.differentRatio * 100.0);
	if (passed)
		CATALYST_INFO("{0}", message);
	else
		CATALYST_ERROR("{0} (fark görüntüsü: {1})", message, diffPath.string());
	return passed;
}

void RenderTestLayer::checkUniform(const std::string& label, const std::vector<uint8_t>& pixels) {
	// Beklenen renk: ilk satırın (arka plan) ortalaması; titreşim gürültüsü ±1.
	double reference[3] = {};
	for (uint32_t x = 0; x < Width; ++x) {
		for (int c = 0; c < 3; ++c)
			reference[c] += pixels[x * 4 + static_cast<size_t>(c)];
	}
	uint32_t maxDifference = 0;
	double sum = 0.0;
	for (size_t p = 0; p < pixels.size(); p += 4) {
		for (int c = 0; c < 3; ++c) {
			const double difference = std::abs(static_cast<double>(pixels[p + static_cast<size_t>(c)]) - reference[c] / Width);
			maxDifference = std::max(maxDifference, static_cast<uint32_t>(std::lround(difference)));
			sum += difference;
		}
	}
	const double mean = sum / (static_cast<double>(Width) * Height * 3.0);
	const bool passed = maxDifference <= MaxUniformDifference;
	++m_comparisons;
	if (!passed)
		++m_failures;
	const std::string message = std::format("[{}] {} tekdüze: en büyük fark {} (sınır {}), ortalama {:.3f}", passed ? "GEÇTİ" : "BAŞARISIZ", label,
		maxDifference, MaxUniformDifference, mean);
	if (passed)
		CATALYST_INFO("{0}", message);
	else
		CATALYST_ERROR("{0}", message);
}

void RenderTestLayer::readResults() {
	RHI::Device& device = Application::get().getGraphicsDevice();
	const GraphicsAPI api = m_apis[m_apiIndex];
	auto& results = m_results[m_apiIndex];
	results.clear();
	for (size_t i = 0; i < testCases().size(); ++i) {
		const char* name = testCases()[i].name;
		std::vector<uint8_t> pixels(ImageBytes);
		if (!device.readBuffer(m_readbacks[i], std::as_writable_bytes(std::span(pixels)))) {
			CATALYST_ERROR("Render testleri: {0} / {1} okunamadı.", toString(api), name);
			++m_failures;
			results.emplace_back();
			continue;
		}
		for (size_t p = 3; p < pixels.size(); p += 4)
			pixels[p] = 255;	// alfa karşılaştırılmaz; PNG'de saydamlık olmasın
		writePng(outputDirectory(api) / std::format("{}.png", name), pixels);

		const std::filesystem::path reference = referencePath(name);
		if (m_updateReferences && m_apiIndex == 0) {
			// Yalnızca olmayan ya da toleransın dışında kalan referanslar yeniden yazılır (git'te gereksiz değişiklik olmasın).
			bool matches = false;
			if (const std::optional<Image> current = Image::loadFromFile(reference);
				current && current->width == Width && current->height == Height && current->format == ImageFormat::RGBA8) {
				std::vector<uint8_t> currentPixels(ImageBytes);
				std::memcpy(currentPixels.data(), current->pixels.data(), ImageBytes);
				const Difference difference = compareImages(pixels, currentPixels);
				matches = difference.differentRatio <= MaxDifferentRatio && difference.meanDifference <= MaxMeanDifference;
			}
			if (!matches && writePng(reference, pixels))
				CATALYST_INFO("Referans yazıldı: {0}", reference.string());
		}
		std::string error;
		const std::optional<Image> expected = Image::loadFromFile(reference, &error);
		if (!expected || expected->width != Width || expected->height != Height || expected->format != ImageFormat::RGBA8) {
			CATALYST_ERROR("Render testleri: referans yok ya da boyutu farklı ({0}). --update-references ile oluşturulabilir.", reference.string());
			++m_comparisons;
			++m_failures;
		}
		else {
			std::vector<uint8_t> expectedPixels(ImageBytes);
			std::memcpy(expectedPixels.data(), expected->pixels.data(), ImageBytes);
			report(std::format("{} / {}", toString(api), name), pixels, expectedPixels, outputDirectory(api) / std::format("{}.diff.png", name));
		}
		if (testCases()[i].uniform)
			checkUniform(std::format("{} / {}", toString(api), name), pixels);
		results.push_back(std::move(pixels));
	}
	compareSameAs();
}

void RenderTestLayer::compareSameAs() {
	const auto& results = m_results[m_apiIndex];
	for (size_t i = 0; i < testCases().size(); ++i) {
		const TestCase& test = testCases()[i];
		if (!test.sameAs)
			continue;
		const auto other = std::find_if(testCases().begin(), testCases().end(), [&](const TestCase& candidate) { return std::string_view(candidate.name) == test.sameAs; });
		const size_t j = static_cast<size_t>(other - testCases().begin());
		if (other == testCases().end() || results[i].empty() || results[j].empty())
			continue;
		const GraphicsAPI api = m_apis[m_apiIndex];
		report(std::format("{} / {} = {}", toString(api), test.name, test.sameAs), results[i], results[j],
			outputDirectory(api) / std::format("{}.vs-{}.diff.png", test.name, test.sameAs));
	}
}

void RenderTestLayer::compareAcrossAPIs() {
	for (size_t api = 1; api < m_apis.size(); ++api) {
		for (size_t i = 0; i < testCases().size(); ++i) {
			if (m_results[0][i].empty() || m_results[api][i].empty())
				continue;
			report(std::format("{} <-> {} / {}", toString(m_apis[0]), toString(m_apis[api]), testCases()[i].name), m_results[api][i], m_results[0][i],
				outputDirectory(m_apis[api]) / std::format("{}.vs-{}.diff.png", testCases()[i].name, toString(m_apis[0])));
		}
	}
}
