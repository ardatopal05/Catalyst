#include "Renderer/ShadowRenderer.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetTypes.h"
#include "Core/Profiler.h"
#include "Renderer/Frustum.h"
#include "Renderer/GpuMaterial.h"
#include "Renderer/RenderView.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <numeric>

using namespace Catalyst;

namespace {
	// Shadow.hlsl'deki ShadowObject ile aynı düzen.
	struct ShadowObject {
		glm::mat4 model;
		glm::mat4 viewProjection;
	};
	static_assert(sizeof(ShadowObject) == 128);

	constexpr uint32_t VariantAlphaMask = 1, VariantDoubleSided = 2, VariantSkinned = 4;
	constexpr float MaxNearExtension = 2000.0f;	// ışığa doğru kürenin önündeki gölge atanlar için en fazla (metre)

	// Morton sırası: n -> (x, y) (bitler sırayla x, y).
	glm::uvec2 mortonDecode(uint32_t n) {
		const auto compact = [](uint32_t v) {
			v &= 0x55555555u;
			v = (v | (v >> 1)) & 0x33333333u;
			v = (v | (v >> 2)) & 0x0F0F0F0Fu;
			v = (v | (v >> 4)) & 0x00FF00FFu;
			v = (v | (v >> 8)) & 0x0000FFFFu;
			return v;
		};
		return { compact(n), compact(n >> 1) };
	}

	// Işığın bakış yönüne dik bir "yukarı".
	glm::vec3 upFor(const glm::vec3& direction) {
		return std::abs(direction.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	}
}

ShadowRenderer::ShadowRenderer(RHI::Device& device, AssetManager& assets) : m_device(device), m_assets(assets) {
	CATALYST_PROFILE_FUNCTION();
	for (uint32_t i = 0; i < 4; ++i) {
		const bool alphaMask = (i & 1) != 0;
		const bool skinned = (i & 2) != 0;
		m_shaders[i] = device.createShader({ .path = "engine://shaders/Shadow.hlsl", .vertexEntry = skinned ? "VSSkinned" : "VSMain",
			.fragmentEntry = alphaMask ? "PSAlphaMask" : "PSMain", .debugName = std::format("Shadow{}{}", skinned ? ".Skinned" : "", alphaMask ? ".AlphaMask" : "") });
	}
	for (uint32_t variant = 0; variant < 8; ++variant) {
		const bool alphaMask = (variant & VariantAlphaMask) != 0;
		const bool doubleSided = (variant & VariantDoubleSided) != 0;
		const bool skinned = (variant & VariantSkinned) != 0;
		RHI::GraphicsPipelineDesc desc;
		desc.shader = m_shaders[(alphaMask ? 1 : 0) | (skinned ? 2 : 0)];
		desc.vertexLayouts = { GpuMesh::getVertexLayout() };
		if (skinned)
			desc.vertexLayouts.push_back(GpuMesh::getSkinVertexLayout());
		desc.rasterizer.cullMode = doubleSided ? RHI::CullMode::None : RHI::CullMode::Back;
		// Eğime göre kaydırma (sabit kaydırma alıcı tarafta, texel boyutuyla: Shadows.hlsli). Işığa doğru kürenin önündeki
		// nesneler yakın düzleme sıkıştırılır (yine gölge atarlar).
		desc.rasterizer.depthBiasSlope = 1.5f;
		desc.rasterizer.depthClamp = true;
		desc.depthStencil = { .depthTest = true, .depthWrite = true, .depthCompare = RHI::CompareOp::Less };
		desc.depthFormat = DepthFormat;
		desc.debugName = std::format("Shadow{}{}{}", skinned ? ".Skinned" : "", alphaMask ? ".AlphaMask" : "", doubleSided ? ".DoubleSided" : "");
		m_pipelines[variant] = device.createGraphicsPipeline(desc);
	}
}

ShadowRenderer::~ShadowRenderer() {
	for (const RHI::PipelineHandle pipeline : m_pipelines)
		m_device.destroyPipeline(pipeline);
	for (const RHI::ShaderHandle shader : m_shaders)
		m_device.destroyShader(shader);
}

void ShadowRenderer::addCaster(const GpuMesh& mesh, const Submesh& submesh, const GpuMaterial& material, const glm::mat4& world,
	RHI::ResourceSetHandle skin, const AABB& bounds) {
	// Kesik saydamlık yalnızca varsayılan Lit materyalinde (malzeme set'inin düzeni bilinen); diğerleri opak atar.
	uint8_t variant = 0;
	if (material.getAlphaMode() == AlphaMode::Mask && material.getShader() == m_assets.getShader(BuiltinAssets::LitShader))
		variant |= VariantAlphaMask;
	if (material.isDoubleSided())
		variant |= VariantDoubleSided;
	if (skin.isValid())
		variant |= VariantSkinned;
	m_casters.push_back({ &mesh, &submesh, &material, &world, skin, bounds, variant });
}

void ShadowRenderer::computeSplits(float nearPlane, float farPlane, float lambda, float (&splits)[CascadeCount]) {
	nearPlane = std::max(nearPlane, 1.0e-3f);
	farPlane = std::max(farPlane, nearPlane * 1.01f);
	for (uint32_t i = 0; i < CascadeCount; ++i) {
		const float t = static_cast<float>(i + 1) / static_cast<float>(CascadeCount);
		const float uniform = nearPlane + (farPlane - nearPlane) * t;
		const float logarithmic = nearPlane * std::pow(farPlane / nearPlane, t);
		splits[i] = uniform + (logarithmic - uniform) * lambda;
	}
	splits[CascadeCount - 1] = farPlane;
}

ShadowRenderer::Sphere ShadowRenderer::sliceBoundingSphere(const RenderView& view, float nearDepth, float farDepth) {
	// Görüş hacminin köşe ışınları (yakın ve uzak düzlem, standart derinlik), dilimin derinliklerinde.
	const glm::mat4 inverse = glm::inverse(view.getViewProjection());
	const float range = std::max(view.farPlane - view.nearPlane, 1.0e-4f);
	glm::vec3 corners[8];
	glm::vec3 nearCenter(0.0f), farCenter(0.0f);
	for (uint32_t i = 0; i < 4; ++i) {
		const glm::vec2 ndc((i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f);
		glm::vec4 a = inverse * glm::vec4(ndc, 0.0f, 1.0f);
		glm::vec4 b = inverse * glm::vec4(ndc, 1.0f, 1.0f);
		const glm::vec3 nearPoint = glm::vec3(a) / a.w;
		const glm::vec3 farPoint = glm::vec3(b) / b.w;
		corners[i] = nearPoint + (farPoint - nearPoint) * ((nearDepth - view.nearPlane) / range);
		corners[i + 4] = nearPoint + (farPoint - nearPoint) * ((farDepth - view.nearPlane) / range);
		nearCenter += corners[i] * 0.25f;
		farCenter += corners[i + 4] * 0.25f;
	}
	// Merkez dilimin ekseninde, yakın ve uzak köşelere eşit uzaklıkta (dilim uzunsa uzak düzlemde): en küçük küreye yakın,
	// yarıçapı yalnızca dilimin şekline bağlı (kameranın dönüşüne değil).
	const glm::vec3 axis = farCenter - nearCenter;
	const float length = glm::length(axis);
	float nearRadius = 0.0f, farRadius = 0.0f;
	for (uint32_t i = 0; i < 4; ++i) {
		nearRadius = std::max(nearRadius, glm::length(corners[i] - nearCenter));
		farRadius = std::max(farRadius, glm::length(corners[i + 4] - farCenter));
	}
	Sphere sphere;
	if (length > 1.0e-5f) {
		const float x = std::clamp((length * length + farRadius * farRadius - nearRadius * nearRadius) / (2.0f * length), 0.0f, length);
		sphere.center = nearCenter + axis * (x / length);
	}
	else {
		sphere.center = nearCenter;
	}
	for (const glm::vec3& corner : corners)
		sphere.radius = std::max(sphere.radius, glm::length(corner - sphere.center));
	// Yuvarlama: kayan noktanın son bitleri frame'den frame'e haritanın ölçeğini oynatmasın.
	sphere.radius = std::ceil(sphere.radius * 16.0f) / 16.0f;
	return sphere;
}

glm::mat4 ShadowRenderer::lightRotation(const glm::vec3& lightDirection) {
	// Dünyanın orijininden bakan sabit bir dönüş: kamera hareket edince değişmez.
	return glm::lookAtRH(glm::vec3(0.0f), lightDirection, upFor(lightDirection));
}

glm::mat4 ShadowRenderer::cascadeMatrix(const Sphere& sphere, const glm::vec3& lightDirection, uint32_t resolution, float nearExtension) {
	const glm::mat4 rotation = lightRotation(lightDirection);
	const float texel = 2.0f * sphere.radius / static_cast<float>(std::max(resolution, 1u));
	glm::vec3 center = glm::vec3(rotation * glm::vec4(sphere.center, 1.0f));
	// Merkez texel adımlarına: kamera kayınca harita tam texel'lerle kayar, kenarlar titremez.
	center.x = std::floor(center.x / texel + 0.5f) * texel;
	center.y = std::floor(center.y / texel + 0.5f) * texel;
	// Işık uzayında bakış -Z: uzaklık = -z.
	const float nearDistance = -center.z - sphere.radius - std::clamp(nearExtension, 0.0f, MaxNearExtension);
	const float farDistance = -center.z + sphere.radius;
	const glm::mat4 projection = glm::orthoRH_ZO(center.x - sphere.radius, center.x + sphere.radius, center.y - sphere.radius,
		center.y + sphere.radius, nearDistance, farDistance);
	return projection * rotation;
}

uint32_t ShadowRenderer::packAtlas(std::span<AtlasRequest> requests, std::vector<glm::uvec2>& positions, uint32_t maxSize) {
	positions.assign(requests.size(), glm::uvec2(0));
	if (requests.empty())
		return 0;
	const auto area = [&] {
		uint64_t total = 0;
		for (const AtlasRequest& request : requests)
			total += static_cast<uint64_t>(request.size) * request.size;
		return total;
	};
	const uint64_t capacity = static_cast<uint64_t>(maxSize) * maxSize;
	for (AtlasRequest& request : requests)
		request.size = std::bit_floor(std::clamp(request.size, MinTileSize, maxSize));
	uint32_t lastGroup = 0;
	for (const AtlasRequest& request : requests)
		lastGroup = std::max(lastGroup, request.group);
	// Sığana kadar: en önemsiz (büyük numaralı) grubun kareleri yarıya; hepsi en küçükteyse en önemsiz grup düşer.
	while (area() > capacity) {
		bool shrunk = false;
		for (int64_t group = lastGroup; group >= 0 && !shrunk; --group) {
			for (AtlasRequest& request : requests) {
				if (request.group == static_cast<uint32_t>(group) && request.size > MinTileSize) {
					request.size /= 2;
					shrunk = true;
				}
			}
		}
		if (shrunk)
			continue;
		for (int64_t group = lastGroup; group >= 0; --group) {
			bool dropped = false;
			for (AtlasRequest& request : requests) {
				if (request.group == static_cast<uint32_t>(group) && request.size > 0) {
					request.size = 0;
					dropped = true;
				}
			}
			if (dropped)
				break;
		}
	}
	// Büyükten küçüğe Morton sırasıyla: 2'nin kuvveti kareler kendi boyutlarına hizalı, boşluksuz dizilir.
	std::vector<uint32_t> order(requests.size());
	std::iota(order.begin(), order.end(), 0u);
	std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return requests[a].size > requests[b].size; });
	uint32_t largest = 0;
	uint64_t offset = 0;	// MinTileSize kareleri cinsinden
	for (const uint32_t index : order) {
		const uint32_t size = requests[index].size;
		if (size == 0)
			continue;
		largest = std::max(largest, size);
		positions[index] = mortonDecode(static_cast<uint32_t>(offset)) * MinTileSize;
		const uint64_t units = size / MinTileSize;
		offset += units * units;
	}
	if (largest == 0)
		return 0;
	const uint64_t used = offset * MinTileSize * MinTileSize;
	uint32_t atlasSize = std::max(MinAtlasSize, largest);
	while (static_cast<uint64_t>(atlasSize) * atlasSize < used)
		atlasSize *= 2;
	return std::min(atlasSize, maxSize);
}

void ShadowRenderer::cullInto(Map& map, const glm::mat4& viewProjection) {
	map.viewProjection = viewProjection;
	map.first = static_cast<uint32_t>(m_drawList.size());
	const Frustum frustum(viewProjection);
	for (uint32_t i = 0; i < m_casters.size(); ++i) {
		const AABB& bounds = m_casters[i].bounds;
		if (!bounds.isValid() || frustum.intersects(bounds))
			m_drawList.push_back(i);
	}
	map.count = static_cast<uint32_t>(m_drawList.size()) - map.first;
}

void ShadowRenderer::prepare(const RenderView& view, const DirectionalLight* directional, std::span<LocalLight> locals, bool showCascades,
	ShadowUniforms& uniforms) {
	CATALYST_PROFILE_FUNCTION();
	m_drawList.clear();
	m_tiles.clear();
	m_directional = false;
	m_atlasSize = 0;
	uniforms.directional = glm::vec4(0.0f);
	uniforms.atlas = glm::vec4(0.0f);
	for (LocalLight& light : locals)
		light.shadowIndex = -1;
	std::sort(m_casters.begin(), m_casters.end(), [](const Caster& a, const Caster& b) {
		if (a.variant != b.variant)
			return a.variant < b.variant;
		if (a.material != b.material && (a.variant & VariantAlphaMask))
			return a.material < b.material;
		return a.mesh < b.mesh;
	});

	// Directional: kaskatlar.
	const float farLimit = directional ? std::min(std::max(directional->distance, view.nearPlane * 2.0f), view.farPlane) : 0.0f;
	if (directional && !m_casters.empty() && farLimit > view.nearPlane) {
		m_directional = true;
		m_cascadeResolution = directional->resolution;
		float splits[CascadeCount];
		computeSplits(view.nearPlane, farLimit, SplitLambda, splits);
		const glm::vec3 lightDirection = glm::normalize(directional->direction);
		const glm::mat4 rotation = lightRotation(lightDirection);
		// Gölge atanların ışık uzayındaki kutuları (bir kez).
		m_lightSpaceBounds.resize(m_casters.size());
		for (size_t i = 0; i < m_casters.size(); ++i)
			m_lightSpaceBounds[i] = m_casters[i].bounds.isValid() ? m_casters[i].bounds.transformed(rotation) : AABB{};
		for (uint32_t cascade = 0; cascade < CascadeCount; ++cascade) {
			// Dilim önceki kaskatın geçiş payından başlar (geçişte iki kaskat da noktayı kapsasın).
			float start = view.nearPlane;
			if (cascade > 0) {
				const float previousStart = cascade > 1 ? splits[cascade - 2] : 0.0f;
				start = splits[cascade - 1] - (splits[cascade - 1] - previousStart) * CascadeBlend;
			}
			const Sphere sphere = sliceBoundingSphere(view, std::max(start, view.nearPlane), splits[cascade]);
			// Küre ışık uzayında: önündeki (ışığa daha yakın) gölge atanlar için yakın düzlem uzatılır.
			const glm::vec3 center = glm::vec3(rotation * glm::vec4(sphere.center, 1.0f));
			const float sphereNear = -center.z - sphere.radius;
			float casterNear = sphereNear;
			for (const AABB& box : m_lightSpaceBounds) {
				if (!box.isValid() || box.max.x < center.x - sphere.radius || box.min.x > center.x + sphere.radius
					|| box.max.y < center.y - sphere.radius || box.min.y > center.y + sphere.radius)
					continue;
				casterNear = std::min(casterNear, -box.max.z);
			}
			// Birkaç metrelik adımlarla: her küçük harekette derinlikler kaymasın.
			const float extension = std::ceil(std::max(sphereNear - casterNear, 0.0f) / 8.0f) * 8.0f;
			const glm::mat4 matrix = cascadeMatrix(sphere, lightDirection, directional->resolution, extension);
			cullInto(m_cascades[cascade], matrix);
			uniforms.cascadeMatrices[cascade] = matrix;
			uniforms.cascadeSplits[cascade] = splits[cascade];
			uniforms.cascadeTexelSizes[cascade] = 2.0f * sphere.radius / static_cast<float>(directional->resolution);
		}
		uniforms.directional = glm::vec4(std::clamp(directional->strength, 0.0f, 1.0f), std::max(directional->bias, 0.0f),
			std::max(directional->normalBias, 0.0f), static_cast<float>(directional->resolution));
		// Son kaskatın son %20'sinde söner.
		const float fadeStart = splits[CascadeCount - 2] + (farLimit - splits[CascadeCount - 2]) * 0.8f;
		uniforms.options = glm::vec4(farLimit, fadeStart, CascadeBlend, showCascades ? 1.0f : 0.0f);
	}

	// Spot ve point: atlas. Önce kameraya en yakınlar.
	std::vector<uint32_t> order;
	for (uint32_t i = 0; i < locals.size(); ++i)
		order.push_back(i);
	std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return locals[a].priority < locals[b].priority; });
	if (order.size() > MaxLocalShadows)
		order.resize(MaxLocalShadows);
	if (m_casters.empty())
		order.clear();
	m_requests.clear();
	for (uint32_t group = 0; group < order.size(); ++group) {
		const LocalLight& light = locals[order[group]];
		for (uint32_t face = 0; face < (light.spot ? 1u : 6u); ++face)
			m_requests.push_back({ light.resolution, group });
	}
	m_atlasSize = packAtlas(m_requests, m_positions);
	if (m_atlasSize == 0)
		return;
	uniforms.atlas = glm::vec4(static_cast<float>(m_atlasSize), 1.0f / static_cast<float>(m_atlasSize), 0.0f, 0.0f);
	const float inverseAtlas = 1.0f / static_cast<float>(m_atlasSize);
	uint32_t request = 0;
	int32_t shadowCount = 0;
	for (uint32_t group = 0; group < order.size(); ++group) {
		LocalLight& light = locals[order[group]];
		const uint32_t faces = light.spot ? 1u : 6u;
		const uint32_t tile = m_requests[request].size;
		if (tile == 0) {
			request += faces;
			continue;
		}
		LocalShadowData& data = uniforms.locals[shadowCount];
		// Karenin kenarında filtre payı: görüş açısı, asıl açı karenin içteki (tile - 2 x pay) texel'ine düşecek kadar geniş.
		const float widen = static_cast<float>(tile) / (static_cast<float>(tile) - 2.0f * TileMargin);
		const float tanHalf = (light.spot ? std::tan(std::clamp(light.halfAngle, glm::radians(1.0f), glm::radians(80.0f))) : 1.0f) * widen;
		const float range = std::max(light.range, 1.0e-2f);
		const float nearPlane = std::max(range * 0.01f, 0.02f);
		const glm::mat4 projection = glm::perspectiveRH_ZO(2.0f * std::atan(tanHalf), 1.0f, nearPlane, range);
		static const glm::vec3 axes[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
		for (uint32_t face = 0; face < faces; ++face, ++request) {
			const glm::vec3 forward = light.spot ? glm::normalize(light.direction) : axes[face];
			const glm::mat4 matrix = projection * glm::lookAtRH(light.position, light.position + forward, upFor(forward));
			Map& map = m_tiles.emplace_back();
			map.x = m_positions[request].x;
			map.y = m_positions[request].y;
			map.size = tile;
			cullInto(map, matrix);
			data.matrices[face] = matrix;
			data.rects[face] = glm::vec4(static_cast<float>(map.x), static_cast<float>(map.y), static_cast<float>(tile), static_cast<float>(tile)) * inverseAtlas;
		}
		data.params = glm::vec4(std::clamp(light.strength, 0.0f, 1.0f), std::max(light.bias, 0.0f), std::max(light.normalBias, 0.0f),
			2.0f * tanHalf / static_cast<float>(tile));
		data.extra = glm::vec4(light.spot ? 0.0f : 1.0f, 0.0f, 0.0f, 0.0f);
		light.shadowIndex = shadowCount++;
	}
}

ShadowRenderer::ViewShadows ShadowRenderer::addPasses(RenderGraph& graph) {
	ViewShadows shadows;
	m_drawCalls = 0;
	if (m_directional) {
		shadows.cascades = graph.createTexture({ .name = "ShadowCascades", .width = m_cascadeResolution, .height = m_cascadeResolution,
			.format = DepthFormat, .dimension = RHI::TextureDimension::Texture2DArray, .arrayLayers = CascadeCount });
		static constexpr const char* names[CascadeCount] = { "ShadowCascade0", "ShadowCascade1", "ShadowCascade2", "ShadowCascade3" };
		for (uint32_t cascade = 0; cascade < CascadeCount; ++cascade) {
			graph.addPass(names[cascade]).depth(shadows.cascades, RHI::LoadOp::Clear, 1.0f, 0, cascade)
				.execute([this, cascade](RGContext& context) { submit(context.commandList, m_cascades[cascade]); });
		}
	}
	if (m_atlasSize > 0) {
		shadows.atlas = graph.createTexture({ .name = "ShadowAtlas", .width = m_atlasSize, .height = m_atlasSize, .format = DepthFormat });
		graph.addPass("ShadowAtlas").depth(shadows.atlas, RHI::LoadOp::Clear, 1.0f)
			.execute([this](RGContext& context) {
				for (const Map& tile : m_tiles) {
					context.commandList.setViewport({ static_cast<float>(tile.x), static_cast<float>(tile.y), static_cast<float>(tile.size),
						static_cast<float>(tile.size), 0.0f, 1.0f });
					context.commandList.setScissor({ static_cast<int32_t>(tile.x), static_cast<int32_t>(tile.y), tile.size, tile.size });
					submit(context.commandList, tile);
				}
			});
	}
	return shadows;
}

void ShadowRenderer::submit(RHI::CommandList& commandList, const Map& map) {
	RHI::PipelineHandle boundPipeline;
	RHI::ResourceSetHandle boundMaterial, boundSkin;
	const GpuMesh* boundMesh = nullptr;
	// Atanlar pipeline'a ve mesh'e göre sıralı (prepare): durum değişimi az.
	for (uint32_t i = map.first; i < map.first + map.count; ++i) {
		const Caster& caster = m_casters[m_drawList[i]];
		const RHI::PipelineHandle pipeline = m_pipelines[caster.variant];
		if (pipeline != boundPipeline) {
			commandList.setPipeline(pipeline);
			boundPipeline = pipeline;
		}
		if ((caster.variant & VariantAlphaMask) && caster.material->getResourceSet() != boundMaterial) {
			commandList.bindResourceSet(1, caster.material->getResourceSet());
			boundMaterial = caster.material->getResourceSet();
		}
		if (caster.mesh != boundMesh) {
			commandList.setVertexBuffer(0, caster.mesh->vertexBuffer);
			if (caster.mesh->skinBuffer.isValid())
				commandList.setVertexBuffer(1, caster.mesh->skinBuffer);
			commandList.setIndexBuffer(caster.mesh->indexBuffer, caster.mesh->indexType);
			boundMesh = caster.mesh;
		}
		if (caster.skin.isValid() && caster.skin != boundSkin) {
			commandList.bindResourceSet(2, caster.skin);
			boundSkin = caster.skin;
		}
		commandList.pushConstants(ShadowObject{ *caster.world, map.viewProjection });
		commandList.drawIndexed(caster.submesh->indexCount, 1, caster.submesh->firstIndex, 0);
		++m_drawCalls;
	}
}
