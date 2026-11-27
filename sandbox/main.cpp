#include <Catalyst.h>

#include <glm/gtc/matrix_transform.hpp>

#include <chrono>
#include <cmath>

using namespace Catalyst;

// Motor geliştirme / test alanı. Kullanıcının son modeli değil (o Faz 5'te Behaviour olacak).
class SandboxLayer : public Layer {
public:
	SandboxLayer() : Layer("SandboxLayer") {}

	void onAttach() override {
		CATALYST_INFO("SandboxLayer eklendi. Esc: çıkış, Space: tek frame testi, V: vsync, F3: başlıktaki istatistikler, "
			"F11: tam ekran, F5: grafik cihazını yeniden oluştur, F6: Vulkan'a geç, B: stres testi");

		RHI::Device& device = Application::get().getGraphicsDevice();

		// Shader: HLSL -> SPIR-V -> (GL için) GLSL. Dosya değişince kendiliğinden yeniden derlenir.
		m_shader = device.createShader({ .path = "engine://shaders/Default.hlsl", .debugName = "Default" });

		m_pipeline = device.createGraphicsPipeline({
			.shader = m_shader,
			.vertexLayouts = { Mesh::getPositionLayout() },
			.colorFormats = { device.getSwapchainFormat() },
			.depthFormat = device.getSwapchainDepthFormat(),
			.debugName = "Default",
		});

		// Kamera: her frame yazılır -> Upload belleği; kopyası tutulmaz (yeniden oluşturmada bir sonraki frame yazar).
		m_cameraBuffer = device.createBuffer({
			.size = sizeof(CameraData),
			.usage = RHI::BufferUsage::Uniform,
			.memory = RHI::MemoryType::Upload,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
			.debugName = "Camera",
		});
		m_frameResources = device.createResourceSet({ .buffers = { { .binding = 0, .buffer = m_cameraBuffer } }, .debugName = "Frame" });

		m_triangle = Mesh::createTriangle(device);
		m_quad = Mesh::createQuad(device);
	}

	void onDetach() override {
		RHI::Device& device = Application::get().getGraphicsDevice();
		m_triangle.destroy(device);
		m_quad.destroy(device);
		device.destroyResourceSet(m_frameResources);
		device.destroyBuffer(m_cameraBuffer);
		device.destroyPipeline(m_pipeline);
		device.destroyShader(m_shader);
		CATALYST_INFO("SandboxLayer çıkarıldı.");
	}

	void onUpdate(Timestep /*ts*/) override {
		CATALYST_PROFILE_FUNCTION();
		Application& app = Application::get();
		Window& window = app.getWindow();
		RHI::Device& device = app.getGraphicsDevice();

		handleInput(app, window, device);

		// Kamera: en-boy oranına göre ortografik projeksiyon (sağ el, derinlik 0..1).
		const float aspect = static_cast<float>(window.getFramebufferWidth()) / static_cast<float>(std::max(window.getFramebufferHeight(), 1u));
		const CameraData camera{ glm::ortho(-aspect, aspect, -1.0f, 1.0f, -1.0f, 1.0f) };
		device.updateBuffer(m_cameraBuffer, camera);

		RHI::CommandList& cmd = device.getCommandList();
		RHI::RenderingInfo rendering;
		rendering.colorAttachments = { { .clearColor = { 0.5f, 0.7f, 0.9f, 1.0f } } };
		rendering.hasDepth = true;
		cmd.beginRendering(rendering);
		{
			RHI::ScopedLabel label(cmd, "Sandbox");
			cmd.setPipeline(m_pipeline);
			cmd.bindResourceSet(0, m_frameResources);

			if (m_stressTest)
				drawStressTest(cmd);
			else
				drawDemo(cmd);
		}
		cmd.endRendering();
	}

	void onEvent(Event& event) override {
		switch (event.getEventType()) {
		case EventType::FramebufferResize:
		case EventType::WindowMinimize:
			CATALYST_TRACE("{0}", event.toString());
			break;
		case EventType::GraphicsDeviceRecreated:
			// Handle'larımız geçerli; Upload buffer'ı (kamera) zaten her frame yazılıyor, yapılacak bir şey yok.
			CATALYST_INFO("{0}", event.toString());
			break;
		default:
			break;
		}
	}
private:
	// HLSL'deki cbuffer Camera ve push constant (ObjectData) ile birebir aynı düzen.
	struct CameraData {
		glm::mat4 viewProjection;
	};
	struct ObjectData {
		glm::mat4 model;
		glm::vec4 color;
	};

	void handleInput(Application& app, Window& window, RHI::Device& device) {
		if (Input::isKeyDown(Key::Escape))
			app.close();

		// isKeyDown tek bir frame true döner; isKeyUp bırakıldığı frame true döner.
		if (Input::isKeyDown(Key::Space))
			CATALYST_INFO("Space basıldı (frame {0})", Time::getFrameCount());
		if (Input::isKeyUp(Key::Space))
			CATALYST_INFO("Space bırakıldı (frame {0})", Time::getFrameCount());

		if (Input::isKeyDown(Key::V)) {
			device.setVSync(!device.isVSync());
			CATALYST_INFO("VSync {0}", device.isVSync() ? "açık" : "kapalı");
		}
		if (Input::isKeyDown(Key::F3))
			window.setShowFrameStats(!window.isShowingFrameStats());
		if (Input::isKeyDown(Key::F11))
			window.setFullscreen(!window.isFullscreen());

		// Çalışırken grafik cihazı değişimi: F5 aynı API ile yeniden kurar (cihaz kaybından kurtulma yolu),
		// F6 Vulkan ister (Faz 4'e kadar desteklenmiyor: mevcut API ile devam edilir).
		if (Input::isKeyDown(Key::F5))
			app.recreateGraphicsDevice();
		if (Input::isKeyDown(Key::F6))
			app.requestGraphicsAPI(GraphicsAPI::Vulkan);

		if (Input::isKeyDown(Key::B)) {
			m_stressTest = !m_stressTest;
			m_stressAccumulatedMs = 0.0;
			m_stressFrames = 0;
			CATALYST_INFO("Stres testi {0} ({1} çizim/frame)", m_stressTest ? "açık" : "kapalı", StressGridSize * StressGridSize);
		}
	}

	void drawMesh(RHI::CommandList& cmd, const Mesh& mesh) {
		cmd.setVertexBuffer(0, mesh.vertexBuffer);
		cmd.setIndexBuffer(mesh.indexBuffer, mesh.indexType);
		cmd.drawIndexed(mesh.indexCount);
	}

	void drawDemo(RHI::CommandList& cmd) {
		cmd.pushConstants(ObjectData{ glm::mat4(1.0f), { 0.2f, 0.8f, 0.4f, 1.0f } });
		drawMesh(cmd, m_quad);

		// Üçgen kameraya biraz daha yakın (z = +0.1) ve dönüyor.
		const float angle = static_cast<float>(Time::getElapsedTime()) * 0.8f;
		const glm::mat4 model = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, 0.0f, 0.1f }), angle, { 0.0f, 0.0f, 1.0f });
		cmd.pushConstants(ObjectData{ model, { 1.0f, 1.0f, 1.0f, 1.0f } });
		drawMesh(cmd, m_triangle);
	}

	// Draw call başına CPU maliyetini ölçmek için: her biri kendi push constant'larıyla N x N küçük quad.
	void drawStressTest(RHI::CommandList& cmd) {
		CATALYST_PROFILE_SCOPE("Sandbox::StressTest");
		const auto start = std::chrono::steady_clock::now();

		cmd.setVertexBuffer(0, m_quad.vertexBuffer);
		cmd.setIndexBuffer(m_quad.indexBuffer, m_quad.indexType);
		const float cell = 2.0f / StressGridSize;
		const float time = static_cast<float>(Time::getElapsedTime());
		for (uint32_t y = 0; y < StressGridSize; ++y) {
			for (uint32_t x = 0; x < StressGridSize; ++x) {
				const glm::vec3 position{ -1.0f + (x + 0.5f) * cell, -1.0f + (y + 0.5f) * cell, 0.0f };
				const glm::mat4 model = glm::scale(glm::translate(glm::mat4(1.0f), position), glm::vec3(cell * 0.8f));
				const float wave = 0.5f + 0.5f * std::sin(time * 2.0f + static_cast<float>(x + y) * 0.1f);
				cmd.pushConstants(ObjectData{ model, { wave, 0.4f, 1.0f - wave, 1.0f } });
				cmd.drawIndexed(m_quad.indexCount);
			}
		}

		m_stressAccumulatedMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (++m_stressFrames == 200) {
			const double perFrameMs = m_stressAccumulatedMs / m_stressFrames;
			CATALYST_INFO("Stres testi: {0} çizim, kayıt süresi ortalama {1:.3f} ms/frame ({2:.3f} µs/çizim)",
				StressGridSize * StressGridSize, perFrameMs, perFrameMs * 1000.0 / (StressGridSize * StressGridSize));
			m_stressAccumulatedMs = 0.0;
			m_stressFrames = 0;
		}
	}

	static constexpr uint32_t StressGridSize = 100;	// 100 x 100 = 10.000 çizim

	RHI::ShaderHandle m_shader;
	RHI::PipelineHandle m_pipeline;
	RHI::BufferHandle m_cameraBuffer;
	RHI::ResourceSetHandle m_frameResources;
	Mesh m_triangle;
	Mesh m_quad;

	bool m_stressTest = false;
	double m_stressAccumulatedMs = 0.0;
	uint32_t m_stressFrames = 0;
};

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
	ApplicationSpecification specification;
	//specification.name = "Catalyst Sandbox";
	//specification.windowWidth = 1280;
	//specification.windowHeight = 720;
	//specification.commandLineArgs = { argc, argv };

	Application app(specification);
	app.emplaceLayer<SandboxLayer>();
	app.run();
}
