#include <doctest/doctest.h>
#include "Renderer/RenderGraph.h"

#include <ostream>

using namespace Catalyst;
using namespace Catalyst::RHI;

// Derleme GPU gerektirmez: atma, ömürler, fiziksel yuvalar, store op'lar ve geçişler doğrudan denetlenir.
namespace {
	constexpr uint32_t Size = 64;

	RGTextureDesc colorDesc(const char* name, Format format = Format::R16G16B16A16_Float) {
		return { .name = name, .width = Size, .height = Size, .format = format };
	}

	TextureDesc outputDesc() {
		TextureDesc desc;
		desc.width = Size;
		desc.height = Size;
		desc.usage = TextureUsage::Sampled | TextureUsage::ColorAttachment;
		return desc;
	}

	bool hasUsage(TextureUsage usage, TextureUsage flag) {
		return (static_cast<uint32_t>(usage) & static_cast<uint32_t>(flag)) != 0;
	}

	bool hasTransition(const RenderGraph& graph, uint32_t pass, RGTexture texture, ResourceState before, ResourceState after) {
		for (const RenderGraph::Transition& transition : graph.getTransitions(pass))
			if (!transition.buffer && transition.resource == texture.index && transition.before == before && transition.after == after)
				return true;
		return false;
	}

	bool hasBufferTransition(std::span<const RenderGraph::Transition> transitions, RGBuffer buffer, ResourceState before, ResourceState after) {
		for (const RenderGraph::Transition& transition : transitions)
			if (transition.buffer && transition.resource == buffer.index && transition.before == before && transition.after == after)
				return true;
		return false;
	}

	bool hasBufferUsage(BufferUsage usage, BufferUsage flag) {
		return (static_cast<uint32_t>(usage) & static_cast<uint32_t>(flag)) != 0;
	}
}

TEST_SUITE("RenderGraph") {
	TEST_CASE("çıktıya katkısı olmayan pass atılır") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture color = graph.createTexture(colorDesc("Color"));
		const RGTexture unused = graph.createTexture(colorDesc("Unused"));
		graph.addPass("Opaque").color(color, LoadOp::Clear);
		graph.addPass("Unused").color(unused, LoadOp::Clear);
		graph.addPass("Composite").sample(color).color(output, LoadOp::DontCare);
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		REQUIRE(report.passes.size() == 3);
		CHECK_FALSE(report.passes[0].culled);
		CHECK(report.passes[1].culled);
		CHECK_FALSE(report.passes[2].culled);
		CHECK_FALSE(report.textures[unused.index].used);
		CHECK(report.textures[color.index].used);
		CHECK(graph.getTransitions(1).empty());
	}

	TEST_CASE("çıktıyı tamamen yeniden yazan pass öncekini gereksiz kılar (debug görünümü)") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture color = graph.createTexture(colorDesc("Color"));
		const RGTexture normals = graph.createTexture(colorDesc("Normals", Format::R10G10B10A2_UNorm));
		graph.addPass("Opaque").color(color, LoadOp::Clear);
		graph.addPass("Normals").color(normals, LoadOp::Clear);
		graph.addPass("Composite").sample(color).color(output, LoadOp::DontCare);
		graph.addPass("DebugView").sample(normals).color(output, LoadOp::DontCare);
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		CHECK(report.passes[0].culled);
		CHECK_FALSE(report.passes[1].culled);
		CHECK(report.passes[2].culled);
		CHECK_FALSE(report.passes[3].culled);
	}

	TEST_CASE("Load ile yükleyen pass önceki yazanı tutar; geçişler ve store op'lar") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture color = graph.createTexture(colorDesc("Color"));
		const RGTexture depth = graph.createTexture({ .name = "Depth", .width = Size, .height = Size, .format = Format::D32_Float });
		graph.addPass("Opaque").color(color, LoadOp::Clear).depth(depth, LoadOp::Clear);
		graph.addPass("Transparent").color(color, LoadOp::Load).depth(depth, LoadOp::Load);
		graph.addPass("Composite").sample(color).color(output, LoadOp::DontCare);
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		for (const RenderGraphReport::Pass& pass : report.passes)
			CHECK_FALSE(pass.culled);

		CHECK(hasTransition(graph, 0, color, ResourceState::Undefined, ResourceState::ColorAttachment));
		CHECK(hasTransition(graph, 0, depth, ResourceState::Undefined, ResourceState::DepthAttachment));
		// Ardışık yazmalar arasında da bariyer (yazma -> yazma sırası).
		CHECK(hasTransition(graph, 1, color, ResourceState::ColorAttachment, ResourceState::ColorAttachment));
		CHECK(hasTransition(graph, 1, depth, ResourceState::DepthAttachment, ResourceState::DepthAttachment));
		CHECK(hasTransition(graph, 2, color, ResourceState::ColorAttachment, ResourceState::ShaderRead));
		CHECK(hasTransition(graph, 2, output, ResourceState::ShaderRead, ResourceState::ColorAttachment));

		const auto final = graph.getFinalTransitions();
		REQUIRE(final.size() == 1);
		CHECK(final[0].resource == output.index);
		CHECK(final[0].before == ResourceState::ColorAttachment);
		CHECK(final[0].after == ResourceState::ShaderRead);

		CHECK(graph.getStoreOp(0, color) == StoreOp::Store);
		CHECK(graph.getStoreOp(1, color) == StoreOp::Store);	// Composite okur
		CHECK(graph.getStoreOp(0, depth) == StoreOp::Store);	// Transparent yükler
		CHECK(graph.getStoreOp(1, depth) == StoreOp::DontCare);	// sonra kimse kullanmıyor
		CHECK(graph.getStoreOp(2, output) == StoreOp::Store);	// içe aktarılan

		CHECK(hasUsage(report.textures[color.index].usage, TextureUsage::ColorAttachment));
		CHECK(hasUsage(report.textures[color.index].usage, TextureUsage::Sampled));
		CHECK_FALSE(hasUsage(report.textures[depth.index].usage, TextureUsage::Sampled));
		CHECK(report.barriers == 7);
	}

	TEST_CASE("ömürleri çakışmayan aynı tanımlı geçici texture'lar tek fiziksel texture'ı paylaşır") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture a = graph.createTexture(colorDesc("A"));
		const RGTexture b = graph.createTexture(colorDesc("B"));
		const RGTexture c = graph.createTexture(colorDesc("C"));
		const RGTexture other = graph.createTexture(colorDesc("Other", Format::R8G8B8A8_UNorm));
		graph.addPass("WriteA").color(a, LoadOp::Clear);
		graph.addPass("AtoB").sample(a).color(b, LoadOp::DontCare);
		graph.addPass("BtoC").sample(b).color(c, LoadOp::DontCare).color(other, LoadOp::Clear);
		graph.addPass("Final").sample(c).sample(other).color(output, LoadOp::DontCare);
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		const auto& textures = report.textures;
		CHECK(textures[a.index].firstPass == 0);
		CHECK(textures[a.index].lastPass == 1);
		CHECK(textures[b.index].firstPass == 1);
		CHECK(textures[b.index].lastPass == 2);
		CHECK(textures[a.index].physical != textures[b.index].physical);	// pass 1'de ikisi de canlı
		CHECK(textures[c.index].physical == textures[a.index].physical);	// A pass 1'de bitti
		CHECK(textures[other.index].physical != textures[a.index].physical);	// farklı format
		CHECK(textures[other.index].physical != textures[b.index].physical);
		CHECK(report.physicalTextures == 3);
		CHECK(report.transientBytes == 3ull * Size * Size * 8 - Size * Size * 4);	// 2 x RGBA16F + 1 x RGBA8
		CHECK(textures[output.index].physical == UINT32_MAX);
		// Paylaşılan yuvayı yeniden kullanan texture baştan başlar (içerik atılır).
		CHECK(hasTransition(graph, 2, c, ResourceState::Undefined, ResourceState::ColorAttachment));
	}

	TEST_CASE("yan etkili pass, çıktısı okunmasa da atılmaz") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture ids = graph.createTexture(colorDesc("Ids", Format::R32_UInt));
		graph.addPass("Ids").color(ids, LoadOp::Clear);
		graph.addPass("Readback", RGPassType::Other).external(ids).sideEffect();
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		CHECK_FALSE(report.passes[0].culled);
		CHECK_FALSE(report.passes[1].culled);
		CHECK(report.passes[1].sideEffect);
		// External: o pass'te dinlenme durumunda (yalnızca attachment kullanımlı texture -> ColorAttachment); önceki
		// yazmanın bitmesi için bariyer yine konur.
		CHECK(hasTransition(graph, 1, ids, ResourceState::ColorAttachment, ResourceState::ColorAttachment));
		CHECK(graph.getStoreOp(0, ids) == StoreOp::Store);
	}

	TEST_CASE("salt okunur derinlik ve örnekleme aynı pass'te tek geçiş") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture depth = graph.createTexture({ .name = "Depth", .width = Size, .height = Size, .format = Format::D32_Float });
		graph.addPass("Prepass").depth(depth, LoadOp::Clear);
		graph.addPass("Decals").color(output, LoadOp::Load).depthRead(depth).sample(depth);
		graph.compile();

		const auto transitions = graph.getTransitions(1);
		uint32_t depthTransitions = 0;
		for (const RenderGraph::Transition& transition : transitions)
			if (!transition.buffer && transition.resource == depth.index)
				++depthTransitions;
		CHECK(depthTransitions == 1);
		CHECK(hasTransition(graph, 1, depth, ResourceState::DepthAttachment, ResourceState::DepthRead));
		CHECK(hasUsage(graph.getReport().textures[depth.index].usage, TextureUsage::Sampled));
		CHECK(graph.getStoreOp(0, depth) == StoreOp::Store);
	}

	TEST_CASE("storage: compute'tan compute'a yazma bariyeri, sonra örnekleme") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture data = graph.createTexture(colorDesc("Data", Format::R32G32B32A32_Float));
		graph.addPass("Generate", RGPassType::Compute).storageWrite(data);
		graph.addPass("Blur", RGPassType::Compute).storageWrite(data);
		graph.addPass("Show").sample(data).color(output, LoadOp::DontCare);
		graph.compile();

		CHECK(hasTransition(graph, 0, data, ResourceState::Undefined, ResourceState::StorageReadWrite));
		CHECK(hasTransition(graph, 1, data, ResourceState::StorageReadWrite, ResourceState::StorageReadWrite));
		CHECK(hasTransition(graph, 2, data, ResourceState::StorageReadWrite, ResourceState::ShaderRead));
		const TextureUsage usage = graph.getReport().textures[data.index].usage;
		CHECK(hasUsage(usage, TextureUsage::Storage));
		CHECK(hasUsage(usage, TextureUsage::Sampled));
	}

	TEST_CASE("swapchain için geçiş konmaz; ona yazan pass atılmaz") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture backbuffer = graph.importSwapchain(Size, Size);
		const RGTexture color = graph.createTexture(colorDesc("Color"));
		graph.addPass("Opaque").color(color, LoadOp::Clear);
		graph.addPass("Composite").sample(color).color(backbuffer, LoadOp::DontCare);
		graph.compile();

		CHECK_FALSE(graph.getReport().passes[1].culled);
		for (const RenderGraph::Transition& transition : graph.getTransitions(1))
			CHECK((transition.buffer || transition.resource != backbuffer.index));
		CHECK(graph.getFinalTransitions().empty());
		CHECK(graph.getReport().textures[backbuffer.index].swapchain);
	}

	TEST_CASE("reset sonrası graph yeniden kurulur; ada göre bulma") {
		RenderGraph graph;
		graph.reset("Bir");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		graph.createTexture(colorDesc("SceneColor"));
		graph.addPass("Clear").color(output, LoadOp::Clear);
		graph.compile();
		CHECK(graph.findTexture("SceneColor").isValid());
		CHECK_FALSE(graph.findTexture("Yok").isValid());

		graph.reset("İki");
		CHECK_FALSE(graph.findTexture("SceneColor").isValid());
		const RGTexture again = graph.importTexture("Output", {}, outputDesc());
		graph.addPass("Clear").color(again, LoadOp::Clear);
		graph.compile();
		CHECK(std::string_view(graph.getReport().name) == "İki");
		CHECK(graph.getReport().passes.size() == 1);
		CHECK(graph.getReport().textures.size() == 1);
		CHECK(graph.getReport().cpuMilliseconds >= 0.0);
	}
	TEST_CASE("buffer: sıfırlama, compute yazma, okuma; içe aktarılan buffer dinlenme durumuna döner") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGTexture color = graph.createTexture(colorDesc("Color"));
		const RGBuffer histogram = graph.createBuffer({ .name = "Histogram", .size = 256 * 4 });
		const RGBuffer exposure = graph.importBuffer("Exposure", {}, 16);
		const RGBuffer unused = graph.createBuffer({ .name = "Unused", .size = 64 });
		graph.addPass("Opaque").color(color, LoadOp::Clear);
		graph.addPass("Clear", RGPassType::Other).external(histogram, true);
		graph.addPass("Histogram", RGPassType::Compute).sample(color).storageWrite(histogram);
		graph.addPass("Adapt", RGPassType::Compute).read(histogram).storageWrite(exposure);
		graph.addPass("Unused", RGPassType::Compute).storageWrite(unused);
		graph.addPass("Composite").sample(color).read(exposure).color(output, LoadOp::DontCare);
		graph.compile();

		const RenderGraphReport& report = graph.getReport();
		for (uint32_t p = 0; p < 6; ++p)
			CHECK(report.passes[p].culled == (p == 4));
		CHECK_FALSE(report.buffers[unused.index].used);
		REQUIRE(report.buffers.size() == 3);
		CHECK(report.buffers[histogram.index].firstPass == 1);
		CHECK(report.buffers[histogram.index].lastPass == 3);
		// Sıfırlama (fillBuffer) kendi bariyerini koyar: ilk kullanımda geçiş yok.
		CHECK(graph.getTransitions(1).empty());
		CHECK(hasBufferTransition(graph.getTransitions(2), histogram, ResourceState::ShaderRead, ResourceState::StorageReadWrite));
		CHECK(hasBufferTransition(graph.getTransitions(3), histogram, ResourceState::StorageReadWrite, ResourceState::ShaderRead));
		CHECK(hasBufferTransition(graph.getTransitions(3), exposure, ResourceState::ShaderRead, ResourceState::StorageReadWrite));
		CHECK(hasBufferTransition(graph.getTransitions(5), exposure, ResourceState::StorageReadWrite, ResourceState::ShaderRead));
		for (const RenderGraph::Transition& transition : graph.getFinalTransitions())
			CHECK_FALSE(transition.buffer);
		CHECK(report.uses[report.passes[2].firstUse + 1].buffer);
		CHECK(hasBufferUsage(report.buffers[histogram.index].usage, BufferUsage::Storage));
	}

	TEST_CASE("buffer: yazanı okunmayan buffer'a yazan pass atılır; indirect argüman") {
		RenderGraph graph;
		graph.reset("Test");
		const RGTexture output = graph.importTexture("Output", {}, outputDesc());
		const RGBuffer arguments = graph.createBuffer({ .name = "Arguments", .size = 16, .usage = BufferUsage::CopySrc });
		const RGBuffer exposure = graph.importBuffer("Exposure", {}, 16);
		graph.addPass("Build", RGPassType::Compute).storageWrite(arguments);
		graph.addPass("Draw").indirect(arguments).color(output, LoadOp::Clear);
		graph.addPass("Write", RGPassType::Compute).storageWrite(exposure);
		graph.compile();

		CHECK_FALSE(graph.getReport().passes[0].culled);
		const BufferUsage usage = graph.getReport().buffers[arguments.index].usage;
		CHECK(hasBufferUsage(usage, BufferUsage::Indirect));
		CHECK(hasBufferUsage(usage, BufferUsage::CopySrc));
		CHECK(hasBufferTransition(graph.getTransitions(1), arguments, ResourceState::StorageReadWrite, ResourceState::IndirectArgument));
		// İçe aktarılana yazan pass atılmaz; sonunda ShaderRead'e döner.
		CHECK_FALSE(graph.getReport().passes[2].culled);
		CHECK(hasBufferTransition(graph.getFinalTransitions(), exposure, ResourceState::StorageReadWrite, ResourceState::ShaderRead));
	}
}
