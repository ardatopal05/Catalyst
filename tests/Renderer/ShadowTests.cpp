#include <doctest/doctest.h>
#include "Catalyst/Scene/Camera.h"
#include "Renderer/RenderView.h"
#include "Renderer/ShadowRenderer.h"
#include "RHI/ShaderCompiler.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

using namespace Catalyst;

namespace {
	RenderView makeView(const glm::vec3& position, const glm::quat& rotation) {
		Camera camera;
		camera.fieldOfView = 60.0f;
		camera.nearClip = 0.1f;
		camera.farClip = 500.0f;
		return RenderView::create(1280, 720, camera, position, rotation);
	}

	// Kamera uzayındaki noktanın dünya karşılığı (dilimin köşelerini bağımsız hesaplamak için).
	glm::vec3 viewPoint(const RenderView& view, float x, float y, float depth) {
		const glm::mat4 cameraWorld = glm::inverse(view.view);
		const float tanHalf = std::tan(glm::radians(30.0f));
		return glm::vec3(cameraWorld * glm::vec4(x * depth * tanHalf * view.getAspectRatio(), y * depth * tanHalf, -depth, 1.0f));
	}

	glm::vec3 shadowCoordinates(const glm::mat4& matrix, const glm::vec3& point) {
		const glm::vec4 clip = matrix * glm::vec4(point, 1.0f);
		const glm::vec3 ndc = glm::vec3(clip) / clip.w;
		return { ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, ndc.z };
	}
}

TEST_SUITE("Gölgeler") {
	TEST_CASE("kaskat dilimleri yakından uzağa artar, sonuncusu gölge mesafesinde biter") {
		float splits[ShadowRenderer::CascadeCount];
		ShadowRenderer::computeSplits(0.1f, 80.0f, ShadowRenderer::SplitLambda, splits);
		CHECK(splits[0] > 0.1f);
		for (uint32_t i = 1; i < ShadowRenderer::CascadeCount; ++i)
			CHECK(splits[i] > splits[i - 1]);
		CHECK(splits[ShadowRenderer::CascadeCount - 1] == doctest::Approx(80.0f));
		// Yakın kaskat küçük (ayrıntı kameranın önünde).
		CHECK(splits[0] < 10.0f);
	}

	TEST_CASE("dilimin küresi dilimi sarar ve kamera dönünce boyutu değişmez") {
		const RenderView a = makeView({ 3.0f, 2.0f, 5.0f }, glm::angleAxis(glm::radians(20.0f), glm::vec3(0, 1, 0)));
		const RenderView b = makeView({ -7.0f, 4.0f, 1.0f }, glm::angleAxis(glm::radians(-115.0f), glm::vec3(0, 1, 0)) * glm::angleAxis(glm::radians(-30.0f), glm::vec3(1, 0, 0)));
		const ShadowRenderer::Sphere sphereA = ShadowRenderer::sliceBoundingSphere(a, 4.0f, 12.0f);
		const ShadowRenderer::Sphere sphereB = ShadowRenderer::sliceBoundingSphere(b, 4.0f, 12.0f);
		CHECK(sphereA.radius == sphereB.radius);
		for (const float depth : { 4.0f, 8.0f, 12.0f }) {
			for (const float x : { -1.0f, 1.0f }) {
				for (const float y : { -1.0f, 1.0f }) {
					const glm::vec3 corner = viewPoint(a, x, y, depth);
					CHECK(glm::length(corner - sphereA.center) <= sphereA.radius + 1.0e-3f);
				}
			}
		}
	}

	TEST_CASE("kaskat kamerayla texel adımlarıyla kayar (kenarlar titremez)") {
		const glm::vec3 lightDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
		constexpr uint32_t Resolution = 2048;
		const glm::vec3 point(1.3f, 0.0f, -4.7f);
		const RenderView first = makeView({ 0.0f, 2.0f, 6.0f }, glm::quat(1, 0, 0, 0));
		const glm::mat4 base = ShadowRenderer::cascadeMatrix(ShadowRenderer::sliceBoundingSphere(first, 2.0f, 10.0f), lightDirection, Resolution);
		const glm::vec3 reference = shadowCoordinates(base, point);
		// Dilimin içindeki nokta haritanın içinde.
		CHECK(reference.x > 0.0f);
		CHECK(reference.x < 1.0f);
		CHECK(reference.y > 0.0f);
		CHECK(reference.y < 1.0f);
		CHECK(reference.z > 0.0f);
		CHECK(reference.z < 1.0f);
		for (const float step : { 0.0013f, 0.017f, 0.31f, 2.7f }) {
			const RenderView moved = makeView({ step, 2.0f + step * 0.5f, 6.0f - step }, glm::quat(1, 0, 0, 0));
			const glm::mat4 matrix = ShadowRenderer::cascadeMatrix(ShadowRenderer::sliceBoundingSphere(moved, 2.0f, 10.0f), lightDirection, Resolution);
			const glm::vec2 texels = (glm::vec2(shadowCoordinates(matrix, point)) - glm::vec2(reference)) * static_cast<float>(Resolution);
			const std::string context = std::format("adım {}: {}, {}", step, texels.x, texels.y);
			INFO(context);
			CHECK(std::abs(texels.x - std::round(texels.x)) < 0.02f);
			CHECK(std::abs(texels.y - std::round(texels.y)) < 0.02f);
		}
	}

	TEST_CASE("gölge atlası: kareler üst üste binmez, atlasın içinde kalır") {
		std::vector<ShadowRenderer::AtlasRequest> requests;
		for (uint32_t face = 0; face < 6; ++face)
			requests.push_back({ 512, 0 });	// point
		requests.push_back({ 1024, 1 });	// spot
		requests.push_back({ 256, 2 });
		requests.push_back({ 300, 3 });		// 2'nin kuvvetine iner: 256
		std::vector<glm::uvec2> positions;
		const uint32_t size = ShadowRenderer::packAtlas(requests, positions);
		CHECK(size == 2048);
		CHECK(requests[8].size == 256);
		for (size_t i = 0; i < requests.size(); ++i) {
			CHECK(positions[i].x + requests[i].size <= size);
			CHECK(positions[i].y + requests[i].size <= size);
			CHECK(positions[i].x % requests[i].size == 0);
			for (size_t j = i + 1; j < requests.size(); ++j) {
				const bool apart = positions[i].x + requests[i].size <= positions[j].x || positions[j].x + requests[j].size <= positions[i].x
					|| positions[i].y + requests[i].size <= positions[j].y || positions[j].y + requests[j].size <= positions[i].y;
				CHECK(apart);
			}
		}
	}

	TEST_CASE("gölge atlası dolunca önce uzaktaki ışıkların kareleri küçülür, sığmayan düşer") {
		std::vector<ShadowRenderer::AtlasRequest> requests;
		for (uint32_t group = 0; group < ShadowRenderer::MaxLocalShadows; ++group) {
			for (uint32_t face = 0; face < 6; ++face)
				requests.push_back({ 1024, group });
		}
		std::vector<glm::uvec2> positions;
		CHECK(ShadowRenderer::packAtlas(requests, positions) == ShadowRenderer::MaxAtlasSize);
		CHECK(requests.front().size == 1024);	// en yakın ışık
		CHECK(requests.back().size == ShadowRenderer::MinTileSize);
		uint64_t area = 0;
		for (const ShadowRenderer::AtlasRequest& request : requests)
			area += static_cast<uint64_t>(request.size) * request.size;
		CHECK(area <= static_cast<uint64_t>(ShadowRenderer::MaxAtlasSize) * ShadowRenderer::MaxAtlasSize);

		// Küçük atlasta en küçük kareler bile sığmıyorsa en önemsiz ışıklar gölgesiz kalır.
		std::vector<ShadowRenderer::AtlasRequest> crowded;
		for (uint32_t group = 0; group < 4; ++group) {
			for (uint32_t face = 0; face < 6; ++face)
				crowded.push_back({ 512, group });
		}
		CHECK(ShadowRenderer::packAtlas(crowded, positions, 512) == 512);
		CHECK(crowded.front().size == ShadowRenderer::MinTileSize);
		CHECK(crowded.back().size == 0);
	}

	TEST_CASE("gölge shader'ları derlenir") {
		RHI::ShaderCompiler compiler;
		REQUIRE(compiler.isAvailable());
		const std::filesystem::path path = std::filesystem::path(CATALYST_TEST_REPO_DIR) / "engine/assets/shaders/Shadow.hlsl";
		for (const char* vertex : { "VSMain", "VSSkinned" }) {
			for (const char* fragment : { "PSMain", "PSAlphaMask" }) {
				RHI::ShaderDesc desc;
				desc.path = "Shadow.hlsl";
				desc.vertexEntry = vertex;
				desc.fragmentEntry = fragment;
				for (const RHI::ShaderTarget target : { RHI::ShaderTarget::SPIRV, RHI::ShaderTarget::GLSL }) {
					const RHI::ShaderCompileResult result = compiler.compile(path, desc, target);
					const std::string context = std::string(vertex) + " / " + fragment + ": " + result.errors;
					INFO(context);
					CHECK(result.success);
				}
			}
		}
	}
}
