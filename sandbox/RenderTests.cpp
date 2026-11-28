#include "RenderTests.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_WINDOWS_UTF8
#include <stb/stb_image_write.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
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

	const SceneEnvironment Environment{};

	std::filesystem::path outputDirectory(GraphicsAPI api) {
		return FileSystem::resolve("project://Library/RenderTests") / toString(api);
	}

	std::filesystem::path referencePath(std::string_view scene) {
		return FileSystem::resolve("project://assets/render-tests") / std::format("{}.png", scene);
	}

	bool writePng(const std::filesystem::path& path, const std::vector<uint8_t>& pixels) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		const std::u8string utf8 = path.u8string();
		return stbi_write_png(reinterpret_cast<const char*>(utf8.c_str()), static_cast<int>(Width), static_cast<int>(Height), 4,
			pixels.data(), static_cast<int>(Width * 4)) != 0;
	}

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

struct RenderTestLayer::Scene {
	const char* name;
	glm::vec3 cameraPosition;
	glm::vec3 cameraTarget;
	bool wireframe = false;
	void (*draw)(RenderTestLayer& layer, SceneRenderer& renderer) = nullptr;
};

namespace {
	void submit(SceneRenderer& renderer, const Mesh& mesh, const Material& material, const glm::mat4& transform) {
		renderer.submit(mesh, mesh.submeshes.front(), material, transform);
	}
}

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

	m_renderer = std::make_unique<SceneRenderer>(device);
	m_sceneTarget = RenderTarget({ .colorFormat = SceneRenderer::ColorFormat, .depthFormat = SceneRenderer::DepthFormat, .name = "RenderTest.Scene" });
	m_displayTarget = RenderTarget({ .colorFormat = RHI::Format::R8G8B8A8_UNorm, .depthFormat = RHI::Format::Unknown, .name = "RenderTest.Display" });
	m_sceneTarget.resize(device, Width, Height);
	m_displayTarget.resize(device, Width, Height);
	for (size_t i = 0; i < scenes().size(); ++i) {
		m_readbacks.push_back(device.createBuffer({
			.size = ImageBytes,
			.usage = RHI::BufferUsage::CopyDst,
			.memory = RHI::MemoryType::Readback,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
			.debugName = std::format("RenderTest.Readback.{}", scenes()[i].name),
		}));
	}

	m_plane = Mesh::create(device, Primitives::plane(24.0f, 1, 12.0f), "Plane");
	m_bigPlane = Mesh::create(device, Primitives::plane(80.0f, 1, 80.0f), "BigPlane");
	m_cube = Mesh::create(device, Primitives::cube(), "Cube");
	m_sphere = Mesh::create(device, Primitives::sphere(), "Sphere");
	m_capsule = Mesh::create(device, Primitives::capsule(0.35f, 1.4f), "Capsule");
	m_checker = TextureLoader::create(device, Image::createCheckerboard(256, 2, { 190, 190, 190, 255 }, { 140, 140, 140, 255 }), ColorSpace::SRGB, "Checker");

	const MaterialDefaults& defaults = m_renderer->getMaterialDefaults();
	m_ground.create(device, defaults, { .specular = 0.08f, .shininess = 16.0f, .albedoMap = m_checker }, "Ground");
	m_fineGround.create(device, defaults, { .specular = 0.0f, .albedoMap = m_checker }, "FineGround");
	m_red.create(device, defaults, { .baseColor = { 0.75f, 0.12f, 0.08f, 1.0f }, .specular = 0.4f, .shininess = 24.0f }, "Red");
	m_blue.create(device, defaults, { .baseColor = { 0.08f, 0.25f, 0.8f, 1.0f }, .specular = 0.9f, .shininess = 96.0f }, "Blue");
	m_green.create(device, defaults, { .baseColor = { 0.15f, 0.6f, 0.2f, 1.0f }, .specular = 0.3f, .shininess = 32.0f }, "Green");
	m_missing.create(device, defaults, { .specular = 0.2f, .albedoMap = m_renderer->getMissingTexture() }, "Missing");

	std::string error;
	if (!m_lantern.load(device, defaults, "project://assets/models/Lantern/Lantern.glb", &error))
		CATALYST_ERROR("Render testleri: Lantern yüklenemedi: {0}", error);

	CATALYST_INFO("Render testleri: {0} sahne, {1}x{2}, API'ler: {3}{4}{5}", scenes().size(), Width, Height, toString(m_apis.front()),
		m_apis.size() > 1 ? " -> " : "", m_apis.size() > 1 ? toString(m_apis[1]) : "");
}

void RenderTestLayer::onDetach() {
	RHI::Device& device = Application::get().getGraphicsDevice();
	m_lantern.destroy(device);
	for (Material* material : { &m_ground, &m_fineGround, &m_red, &m_blue, &m_green, &m_missing })
		material->destroy(device);
	for (Mesh* mesh : { &m_plane, &m_bigPlane, &m_cube, &m_sphere, &m_capsule })
		mesh->destroy(device);
	device.destroyTexture(m_checker);
	for (RHI::BufferHandle buffer : m_readbacks)
		device.destroyBuffer(buffer);
	m_displayTarget.destroy(device);
	m_sceneTarget.destroy(device);
	m_renderer.reset();
}

void RenderTestLayer::onEvent(Event& event) {
	if (event.getEventType() != EventType::GraphicsDeviceRecreated)
		return;
	// Yeni API'de baştan: Lantern'in verisi dosyadan yeniden yüklenir (OwnerReuploads), gerisini RHI kurdu.
	m_lantern.reupload(Application::get().getGraphicsDevice());
	m_sceneIndex = 0;
	m_phase = Phase::Render;
}

glm::mat4 RenderTestLayer::lanternMatrix() const {
	// ~2 birim boyunda, tabanı orijinde (sandbox'taki gibi).
	const AABB& bounds = m_lantern.getBounds();
	if (!bounds.isValid())
		return glm::mat4(1.0f);
	const glm::vec3 size = bounds.max - bounds.min;
	const float scale = 2.0f / std::max({ size.x, size.y, size.z, 1.0e-4f });
	const glm::vec3 center = bounds.getCenter();
	return glm::translate(glm::scale(glm::mat4(1.0f), glm::vec3(scale)), { -center.x, -bounds.min.y, -center.z });
}

// Sahneler sabittir: zaman, pencere boyutu ya da kullanıcı ayarına bağlı hiçbir şey yok.
const std::array<RenderTestLayer::Scene, RenderTestLayer::SceneCount>& RenderTestLayer::scenes() {
	static const std::array<Scene, SceneCount> list = { {
		// glTF: texture'lar (sRGB/linear), normal map + tangent'lar, emissive, mip'ler
		{ "lantern", { 2.0f, 1.7f, 2.6f }, { 0.0f, 1.0f, 0.0f }, false, [](RenderTestLayer& layer, SceneRenderer& renderer) {
			submit(renderer, layer.m_plane, layer.m_ground, glm::mat4(1.0f));
			layer.m_lantern.draw(renderer, layer.lanternMatrix());
		} },
		// Primitive'ler, materyaller, missing texture, eşit olmayan ölçek, debug çizgileri (blend + depth testi)
		{ "primitives", { 0.0f, 1.8f, 5.0f }, { 0.0f, 1.0f, 0.0f }, false, [](RenderTestLayer& layer, SceneRenderer& renderer) {
			submit(renderer, layer.m_plane, layer.m_ground, glm::mat4(1.0f));
			submit(renderer, layer.m_cube, layer.m_red, glm::translate(glm::mat4(1.0f), { -2.6f, 0.5f, 0.4f }));
			submit(renderer, layer.m_sphere, layer.m_blue, glm::translate(glm::mat4(1.0f), { 2.5f, 0.5f, 0.6f }));
			submit(renderer, layer.m_capsule, layer.m_green, glm::translate(glm::mat4(1.0f), { -1.4f, 0.7f, -2.2f }));
			const glm::mat4 squashed = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), { 1.6f, 0.4f, -2.4f }), glm::radians(30.0f), { 0, 1, 0 }), { 1.6f, 0.8f, 0.8f });
			submit(renderer, layer.m_cube, layer.m_missing, squashed);
			DebugDraw::grid({ 0.0f, 0.002f, 0.0f }, 24.0f, 1.0f, { 0.25f, 0.25f, 0.28f, 0.6f }, 4);
			DebugDraw::axes(Transform{}, 1.0f);
			DebugDraw::arrow({ 0.4f, 4.5f, 0.5f }, { -0.4f, 3.3f, -0.5f }, { 1.0f, 0.85f, 0.2f, 1.0f });
			DebugDraw::sphere({ 2.5f, 0.5f, 0.6f }, 0.7f, { 0.2f, 1.0f, 0.6f, 1.0f }, 24);
		} },
		// Yatık açıyla uzanan damalı zemin: mip üretimi ve anizotropik filtreleme
		{ "texture-filtering", { 0.0f, 0.6f, 6.0f }, { 0.0f, 0.0f, -10.0f }, false, [](RenderTestLayer& layer, SceneRenderer& renderer) {
			submit(renderer, layer.m_bigPlane, layer.m_fineGround, glm::mat4(1.0f));
		} },
		// Wireframe (polygon mode line) ve çift taraflı olmayan materyallerin arka yüz kırpması
		{ "wireframe", { 0.0f, 1.4f, 3.2f }, { 0.0f, 0.6f, 0.0f }, true, [](RenderTestLayer& layer, SceneRenderer& renderer) {
			submit(renderer, layer.m_sphere, layer.m_blue, glm::translate(glm::mat4(1.0f), { -0.8f, 0.6f, 0.0f }));
			submit(renderer, layer.m_capsule, layer.m_green, glm::translate(glm::mat4(1.0f), { 0.8f, 0.8f, 0.0f }));
		} },
	} };
	return list;
}

void RenderTestLayer::renderScene(const Scene& scene, RHI::CommandList& commandList) {
	Transform camera;
	camera.position = scene.cameraPosition;
	camera.lookAt(scene.cameraTarget);
	m_renderer->getSettings().wireframe = scene.wireframe;
	DebugDraw::clear();

	m_renderer->beginScene(commandList, m_sceneTarget, Camera{}, camera, Environment);
	scene.draw(*this, *m_renderer);
	m_renderer->endScene();
	m_renderer->composite(commandList, m_sceneTarget.getColor(), m_displayTarget.getColor());
	commandList.copyTextureToBuffer(m_displayTarget.getColor(), 0, {}, m_readbacks[m_sceneIndex]);
	// İlerleme ekranda da görünsün.
	m_renderer->composite(commandList, m_sceneTarget.getColor());
}

void RenderTestLayer::onUpdate(Timestep) {
	Application& app = Application::get();
	RHI::Device& device = app.getGraphicsDevice();
	switch (m_phase) {
	case Phase::Render:
		renderScene(scenes()[m_sceneIndex], device.getCommandList());
		if (++m_sceneIndex == scenes().size())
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

void RenderTestLayer::readResults() {
	RHI::Device& device = Application::get().getGraphicsDevice();
	const GraphicsAPI api = m_apis[m_apiIndex];
	auto& results = m_results[m_apiIndex];
	results.clear();
	for (size_t i = 0; i < scenes().size(); ++i) {
		const char* name = scenes()[i].name;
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
			if (writePng(reference, pixels))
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
		results.push_back(std::move(pixels));
	}
}

void RenderTestLayer::compareAcrossAPIs() {
	for (size_t api = 1; api < m_apis.size(); ++api) {
		for (size_t i = 0; i < scenes().size(); ++i) {
			if (m_results[0][i].empty() || m_results[api][i].empty())
				continue;
			report(std::format("{} <-> {} / {}", toString(m_apis[0]), toString(m_apis[api]), scenes()[i].name), m_results[api][i], m_results[0][i],
				outputDirectory(m_apis[api]) / std::format("{}.vs-{}.diff.png", scenes()[i].name, toString(m_apis[0])));
		}
	}
}
