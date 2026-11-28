#include "Renderer/SceneRenderer.h"
#include "Renderer/Camera.h"
#include "Renderer/DebugDraw.h"
#include "Renderer/Image.h"
#include "Renderer/Mesh.h"
#include "Renderer/RenderTarget.h"
#include "Renderer/TextureLoader.h"
#include "Core/Assert.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <cmath>
#include <format>

using namespace Catalyst;

namespace {
	float srgbToLinear(float value) {
		return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
	glm::vec3 srgbToLinear(const glm::vec3& color) {
		return { srgbToLinear(color.r), srgbToLinear(color.g), srgbToLinear(color.b) };
	}
	uint64_t handleKey(RHI::TextureHandle texture) {
		return (static_cast<uint64_t>(texture.generation) << 32) | texture.index;
	}
}

SceneRenderer::SceneRenderer(RHI::Device& device) : m_device(device) {
	CATALYST_PROFILE_FUNCTION();

	// Yerleşik texture'lar (Faz 6'da built-in asset'ler)
	m_whiteTexture = TextureLoader::create(device, Image::createSolid(1, 1, { 255, 255, 255, 255 }), ColorSpace::SRGB, "Builtin.White", false);
	m_flatNormalTexture = TextureLoader::create(device, Image::createSolid(1, 1, { 128, 128, 255, 255 }), ColorSpace::Linear, "Builtin.FlatNormal", false);
	m_missingTexture = TextureLoader::create(device, TextureLoader::createMissingImage(), ColorSpace::SRGB, "Builtin.Missing", false);

	m_materialSampler = device.createSampler({ .maxAnisotropy = 8.0f, .debugName = "Material" });
	m_compositeSampler = device.createSampler({
		.mipFilter = RHI::Filter::Nearest,
		.addressU = RHI::AddressMode::ClampToEdge, .addressV = RHI::AddressMode::ClampToEdge, .addressW = RHI::AddressMode::ClampToEdge,
		.debugName = "Composite",
	});
	m_materialDefaults = { m_whiteTexture, m_flatNormalTexture, m_materialSampler };

	for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view) {
			m_frameBuffers[frame][view] = device.createBuffer({
				.size = sizeof(FrameUniforms),
				.usage = RHI::BufferUsage::Uniform,
				.memory = RHI::MemoryType::Upload,
				.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("SceneFrame[{}][{}]", frame, view),
			});
			m_frameSets[frame][view] = device.createResourceSet({
				.buffers = { { .binding = 0, .buffer = m_frameBuffers[frame][view] } },
				.debugName = "SceneFrame",
			});
		}
	}
	createPipelines();
}

SceneRenderer::~SceneRenderer() {
	for (auto& [key, cached] : m_compositeSets)
		m_device.destroyResourceSet(cached.set);
	for (auto& [format, pipeline] : m_compositePipelines)
		m_device.destroyPipeline(pipeline);
	for (auto& variants : m_litPipelines)
		for (RHI::PipelineHandle pipeline : variants)
			m_device.destroyPipeline(pipeline);
	m_device.destroyPipeline(m_debugPipeline);
	for (uint32_t frame = 0; frame < RHI::MaxFramesInFlight; ++frame) {
		m_device.destroyBuffer(m_debugVertexBuffers[frame]);
		for (uint32_t view = 0; view < MaxViewsPerFrame; ++view) {
			m_device.destroyResourceSet(m_frameSets[frame][view]);
			m_device.destroyBuffer(m_frameBuffers[frame][view]);
		}
	}
	m_device.destroyShader(m_litShader);
	m_device.destroyShader(m_debugShader);
	m_device.destroyShader(m_compositeShader);
	m_device.destroySampler(m_materialSampler);
	m_device.destroySampler(m_compositeSampler);
	m_device.destroyTexture(m_whiteTexture);
	m_device.destroyTexture(m_flatNormalTexture);
	m_device.destroyTexture(m_missingTexture);
}

void SceneRenderer::createPipelines() {
	m_litShader = m_device.createShader({ .path = "engine://shaders/Lit.hlsl", .debugName = "Lit" });
	m_debugShader = m_device.createShader({ .path = "engine://shaders/DebugLines.hlsl", .debugName = "DebugLines" });
	m_compositeShader = m_device.createShader({ .path = "engine://shaders/Composite.hlsl", .debugName = "Composite" });

	for (int doubleSided = 0; doubleSided < 2; ++doubleSided) {
		for (int wireframe = 0; wireframe < 2; ++wireframe) {
			RHI::GraphicsPipelineDesc desc;
			desc.shader = m_litShader;
			desc.vertexLayouts = { Mesh::getVertexLayout() };
			desc.rasterizer.cullMode = doubleSided ? RHI::CullMode::None : RHI::CullMode::Back;
			desc.rasterizer.polygonMode = wireframe ? RHI::PolygonMode::Line : RHI::PolygonMode::Fill;
			desc.colorFormats = { ColorFormat };
			desc.depthFormat = DepthFormat;
			desc.debugName = std::format("Lit{}{}", doubleSided ? ".DoubleSided" : "", wireframe ? ".Wireframe" : "");
			m_litPipelines[doubleSided][wireframe] = m_device.createGraphicsPipeline(desc);
		}
	}

	RHI::GraphicsPipelineDesc debug;
	debug.shader = m_debugShader;
	debug.vertexLayouts = { RHI::VertexLayout{
		{ RHI::ShaderDataType::Float3, "POSITION" },
		{ RHI::ShaderDataType::UByte4Norm, "COLOR0" },
	} };
	debug.topology = RHI::PrimitiveTopology::LineList;
	debug.rasterizer.cullMode = RHI::CullMode::None;
	debug.depthStencil = { .depthTest = true, .depthWrite = false, .depthCompare = RHI::CompareOp::LessOrEqual };
	debug.blend = { .enabled = true };
	debug.colorFormats = { ColorFormat };
	debug.depthFormat = DepthFormat;
	debug.debugName = "DebugLines";
	m_debugPipeline = m_device.createGraphicsPipeline(debug);
}

RHI::PipelineHandle SceneRenderer::getCompositePipeline(RHI::Format format) {
	if (auto it = m_compositePipelines.find(format); it != m_compositePipelines.end())
		return it->second;
	RHI::GraphicsPipelineDesc desc;
	desc.shader = m_compositeShader;
	desc.rasterizer.cullMode = RHI::CullMode::None;
	desc.depthStencil = { .depthTest = false, .depthWrite = false };
	desc.colorFormats = { format };
	desc.debugName = "Composite";
	const RHI::PipelineHandle pipeline = m_device.createGraphicsPipeline(desc);
	m_compositePipelines.emplace(format, pipeline);
	return pipeline;
}

RHI::ResourceSetHandle SceneRenderer::getCompositeResourceSet(RHI::TextureHandle source) {
	const uint64_t frame = m_device.getFrameNumber();
	// Kullanılmayanlar (ör. boyutlanınca silinen eski render target'ların set'leri) temizlenir.
	std::erase_if(m_compositeSets, [&](const auto& entry) {
		const bool unused = frame > entry.second.lastUsedFrame + RHI::MaxFramesInFlight + 1;
		if (unused)
			m_device.destroyResourceSet(entry.second.set);
		return unused;
	});

	auto it = m_compositeSets.find(handleKey(source));
	if (it == m_compositeSets.end()) {
		const RHI::ResourceSetHandle set = m_device.createResourceSet({
			.textures = { { .binding = 0, .texture = source } },
			.samplers = { { .binding = 0, .sampler = m_compositeSampler } },
			.debugName = "Composite",
		});
		it = m_compositeSets.emplace(handleKey(source), CachedSet{ set, frame }).first;
	}
	it->second.lastUsedFrame = frame;
	return it->second.set;
}

void SceneRenderer::beginScene(RHI::CommandList& commandList, const RenderTarget& target, const Camera& camera, const Transform& cameraTransform,
	const SceneEnvironment& environment) {
	CATALYST_PROFILE_FUNCTION();
	CATALYST_CORE_ASSERT(!m_commandList, "SceneRenderer::beginScene: önceki sahne endScene ile kapatılmadı.");
	if (!target.isValid())
		return;
	if (m_viewFrame != m_device.getFrameNumber()) {
		m_viewFrame = m_device.getFrameNumber();
		m_viewIndex = 0;
	}
	if (m_viewIndex >= MaxViewsPerFrame) {
		CATALYST_CORE_ERROR("SceneRenderer: frame başına en fazla {0} görünüm çizilebilir.", MaxViewsPerFrame);
		return;
	}
	if (!m_formatWarningShown && (target.getDesc().colorFormat != ColorFormat || target.getDesc().depthFormat != DepthFormat)) {
		CATALYST_CORE_WARN("SceneRenderer: '{0}' hedefinin formatları beklenenden farklı (pipeline'lar R16G16B16A16_Float + D32_Float için).", target.getDesc().name);
		m_formatWarningShown = true;
	}

	const uint32_t slot = m_device.getFrameIndex();
	FrameUniforms uniforms;
	uniforms.viewProjection = camera.getProjectionMatrix(target.getAspectRatio()) * Camera::getViewMatrix(cameraTransform);
	uniforms.cameraPosition = glm::vec4(cameraTransform.position, 1.0f);
	const glm::vec3 direction = glm::length(environment.light.direction) > 0.0f ? glm::normalize(environment.light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
	uniforms.lightDirection = glm::vec4(direction, 0.0f);
	uniforms.lightColor = glm::vec4(srgbToLinear(environment.light.color) * environment.light.intensity, 1.0f);
	uniforms.ambientColor = glm::vec4(srgbToLinear(environment.ambientColor) * environment.ambientIntensity, 1.0f);
	m_device.updateBuffer(m_frameBuffers[slot][m_viewIndex], uniforms);

	const glm::vec3 clear = srgbToLinear(environment.clearColor);
	m_commandList = &commandList;
	commandList.beginLabel("Scene");
	commandList.beginRendering(target.makeRenderingInfo({ clear.r, clear.g, clear.b, 1.0f }));
	commandList.bindResourceSet(0, m_frameSets[slot][m_viewIndex]);
	m_boundPipeline = {};
	m_boundMaterial = {};
}

void SceneRenderer::submit(const Mesh& mesh, const Submesh& submesh, const Material& material, const glm::mat4& transform) {
	if (!m_commandList || !mesh.isValid() || !material.isValid())
		return;
	RHI::CommandList& cmd = *m_commandList;
	const MaterialProperties& properties = material.getProperties();
	const RHI::PipelineHandle pipeline = m_litPipelines[properties.doubleSided ? 1 : 0][m_settings.wireframe ? 1 : 0];
	if (pipeline != m_boundPipeline) {
		cmd.setPipeline(pipeline);
		m_boundPipeline = pipeline;
	}
	if (material.getResourceSet() != m_boundMaterial) {
		cmd.bindResourceSet(1, material.getResourceSet());
		m_boundMaterial = material.getResourceSet();
	}
	cmd.setVertexBuffer(0, mesh.vertexBuffer);
	cmd.setIndexBuffer(mesh.indexBuffer, mesh.indexType);
	cmd.pushConstants(ObjectData{ transform, glm::transpose(glm::inverse(transform)) });
	cmd.drawIndexed(submesh.indexCount, 1, submesh.firstIndex, 0);
}

void SceneRenderer::submit(const Mesh& mesh, std::span<const Material> materials, const glm::mat4& transform) {
	if (materials.empty())
		return;
	for (const Submesh& submesh : mesh.submeshes) {
		const Material& material = materials[submesh.materialIndex < materials.size() ? submesh.materialIndex : 0];
		submit(mesh, submesh, material, transform);
	}
}

void SceneRenderer::endScene() {
	if (!m_commandList)
		return;
	if (m_settings.debugDraw)
		drawDebugLines();
	m_commandList->endRendering();
	m_commandList->endLabel();
	m_commandList = nullptr;
	++m_viewIndex;
}

void SceneRenderer::drawDebugLines() {
	const std::span<const DebugDraw::LineVertex> vertices = DebugDraw::getVertices();
	if (vertices.empty())
		return;
	CATALYST_PROFILE_FUNCTION();
	const uint32_t slot = m_device.getFrameIndex();
	// Aynı frame'deki ikinci görünüm aynı çizgileri yeniden yüklemez.
	if (m_debugUploadedFrame != m_device.getFrameNumber()) {
		const uint64_t bytes = vertices.size_bytes();
		if (!m_debugVertexBuffers[slot].isValid() || m_debugVertexCapacity[slot] < bytes) {
			m_device.destroyBuffer(m_debugVertexBuffers[slot]);
			m_debugVertexCapacity[slot] = std::max<uint64_t>(bytes + bytes / 2, 64 * 1024);
			m_debugVertexBuffers[slot] = m_device.createBuffer({
				.size = m_debugVertexCapacity[slot],
				.usage = RHI::BufferUsage::Vertex,
				.memory = RHI::MemoryType::Upload,
				.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
				.debugName = std::format("DebugLines[{}]", slot),
			});
		}
		m_device.updateBuffer(m_debugVertexBuffers[slot], std::as_bytes(vertices));
		m_debugUploadedFrame = m_device.getFrameNumber();
		m_debugVertexCount = static_cast<uint32_t>(vertices.size());
	}

	RHI::CommandList& cmd = *m_commandList;
	RHI::ScopedLabel label(cmd, "DebugDraw");
	cmd.setPipeline(m_debugPipeline);
	m_boundPipeline = m_debugPipeline;
	cmd.setVertexBuffer(0, m_debugVertexBuffers[slot]);
	cmd.draw(m_debugVertexCount);
}

void SceneRenderer::composite(RHI::CommandList& commandList, RHI::TextureHandle source, RHI::TextureHandle output) {
	CATALYST_PROFILE_FUNCTION();
	if (!m_device.getTextureDesc(source))
		return;
	RHI::Format format = RHI::Format::SwapchainColor;	// API değişince pipeline o anki swapchain formatıyla kurulur
	if (output.isValid()) {
		const RHI::TextureDesc* desc = m_device.getTextureDesc(output);
		if (!desc)
			return;
		format = desc->format;
	}

	RHI::RenderingInfo rendering;
	rendering.colorAttachments = { { .texture = output, .loadOp = RHI::LoadOp::DontCare } };
	RHI::ScopedLabel label(commandList, "Composite");
	commandList.beginRendering(rendering);
	commandList.setPipeline(getCompositePipeline(format));
	commandList.bindResourceSet(0, getCompositeResourceSet(source));
	commandList.pushConstants(m_settings.exposure);
	commandList.draw(3);
	commandList.endRendering();
}
