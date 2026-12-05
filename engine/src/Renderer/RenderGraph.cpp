#include "Renderer/RenderGraph.h"
#include "Core/Assert.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "RHI/CommandList.h"
#include "RHI/RHIDevice.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <optional>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	bool isWrite(RGAccess access) {
		return access == RGAccess::StorageWrite || access == RGAccess::ColorTarget || access == RGAccess::DepthTarget || access == RGAccess::ExternalWrite;
	}

	BufferUsage bufferUsageOf(RGAccess access) {
		switch (access) {
		case RGAccess::Sampled:
		case RGAccess::StorageRead:
		case RGAccess::StorageWrite: return BufferUsage::Storage;
		case RGAccess::Indirect:     return BufferUsage::Indirect;
		default: break;
		}
		return BufferUsage::None;
	}

	TextureUsage usageOf(RGAccess access) {
		switch (access) {
		case RGAccess::Sampled:      return TextureUsage::Sampled;
		case RGAccess::StorageRead:
		case RGAccess::StorageWrite: return TextureUsage::Storage;
		case RGAccess::ColorTarget:  return TextureUsage::ColorAttachment;
		case RGAccess::DepthTarget:
		case RGAccess::DepthRead:    return TextureUsage::DepthStencilAttachment;
		case RGAccess::External:
		case RGAccess::ExternalWrite:
		case RGAccess::Indirect:     break;
		}
		return TextureUsage::None;
	}

	bool isWritableState(ResourceState state) {
		return state == ResourceState::ColorAttachment || state == ResourceState::DepthAttachment || state == ResourceState::StorageReadWrite;
	}

	bool sameShape(const TextureDesc& a, const TextureDesc& b) {
		return a.width == b.width && a.height == b.height && a.mipLevels == b.mipLevels && a.format == b.format && a.usage == b.usage
			&& a.dimension == b.dimension && a.arrayLayers == b.arrayLayers && a.depth == b.depth;
	}

	uint64_t textureBytes(const TextureDesc& desc) {
		uint64_t bytes = 0;
		const bool volume = desc.dimension == TextureDimension::Texture3D;
		for (uint32_t mip = 0; mip < std::max(desc.mipLevels, 1u); ++mip) {
			const uint64_t slices = volume ? mipSize(desc.depth, mip) : desc.arrayLayers;
			bytes += static_cast<uint64_t>(mipSize(desc.width, mip)) * mipSize(desc.height, mip) * slices * getFormatSize(desc.format);
		}
		return bytes;
	}

	double millisecondsSince(std::chrono::steady_clock::time_point start) {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
}

// --- RGContext ---

TextureHandle RGContext::getTexture(RGTexture texture) const {
	return texture.isValid() && texture.index < m_graph.m_textures.size() ? m_graph.m_textures[texture.index].resolved : TextureHandle();
}

uint32_t RGContext::getWidth(RGTexture texture) const {
	return m_graph.getDesc(texture).width;
}

uint32_t RGContext::getHeight(RGTexture texture) const {
	return m_graph.getDesc(texture).height;
}

BufferHandle RGContext::getBuffer(RGBuffer buffer) const {
	return buffer.isValid() && buffer.index < m_graph.m_buffers.size() ? m_graph.m_buffers[buffer.index].resolved : BufferHandle();
}

// --- Havuz ---

RenderGraphPool::~RenderGraphPool() {
	for (Entry& entry : m_entries)
		m_device.destroyTexture(entry.texture);
	for (BufferEntry& entry : m_buffers)
		m_device.destroyBuffer(entry.buffer);
}

void RenderGraphPool::collect() {
	const uint64_t frame = m_device.getFrameNumber();
	if (m_collectedFrame == frame)
		return;
	m_collectedFrame = frame;
	// Bir önceki frame'de de kullanılmayanlar (ör. görünüm boyutlandı) bırakılır; GPU'nun işi bitince silinir.
	std::erase_if(m_entries, [&](Entry& entry) {
		const bool unused = !entry.acquired && frame > entry.lastUsedFrame + 1;
		if (unused)
			m_device.destroyTexture(entry.texture);
		return unused;
	});
	std::erase_if(m_buffers, [&](BufferEntry& entry) {
		const bool unused = !entry.acquired && frame > entry.lastUsedFrame + 1;
		if (unused)
			m_device.destroyBuffer(entry.buffer);
		return unused;
	});
}

TextureHandle RenderGraphPool::acquire(const TextureDesc& desc, const char* name) {
	collect();
	const uint64_t frame = m_device.getFrameNumber();
	for (Entry& entry : m_entries) {
		if (entry.acquired || !sameShape(entry.desc, desc))
			continue;
		entry.acquired = true;
		entry.lastUsedFrame = frame;
		return entry.texture;
	}
	// Yeni texture: adı (debug araçları için) yalnızca oluşturulurken.
	Entry entry;
	entry.desc = desc;
	entry.desc.recreatePolicy = RecreatePolicy::OwnerReuploads;	// içerik her frame yeniden yazılır
	entry.desc.debugName = std::format("RenderGraph.{}", name ? name : "Transient");
	entry.texture = m_device.createTexture(entry.desc);
	entry.desc.debugName.clear();
	entry.acquired = true;
	entry.lastUsedFrame = frame;
	m_entries.push_back(std::move(entry));
	return m_entries.back().texture;
}

BufferHandle RenderGraphPool::acquireBuffer(uint64_t size, BufferUsage usage, const char* name) {
	collect();
	const uint64_t frame = m_device.getFrameNumber();
	for (BufferEntry& entry : m_buffers) {
		if (entry.acquired || entry.size != size || entry.usage != usage)
			continue;
		entry.acquired = true;
		entry.lastUsedFrame = frame;
		return entry.buffer;
	}
	BufferDesc desc;
	desc.size = size;
	desc.usage = usage;
	desc.recreatePolicy = RecreatePolicy::OwnerReuploads;
	desc.debugName = std::format("RenderGraph.{}", name ? name : "Transient");
	BufferEntry& entry = m_buffers.emplace_back();
	entry.size = size;
	entry.usage = usage;
	entry.buffer = m_device.createBuffer(desc);
	entry.acquired = true;
	entry.lastUsedFrame = frame;
	return entry.buffer;
}

void RenderGraphPool::releaseAll() {
	for (Entry& entry : m_entries)
		entry.acquired = false;
	for (BufferEntry& entry : m_buffers)
		entry.acquired = false;
}

uint64_t RenderGraphPool::getBytes() const {
	uint64_t bytes = 0;
	for (const Entry& entry : m_entries)
		bytes += textureBytes(entry.desc);
	for (const BufferEntry& entry : m_buffers)
		bytes += entry.size;
	return bytes;
}

// --- Kurulum ---

void RenderGraph::reset(const char* name) {
	m_name = name ? name : "";
	m_textures.clear();
	m_buffers.clear();
	m_passes.clear();
	m_uses.clear();
	m_transitions.clear();
	m_finalTransitions.clear();
	m_physical.clear();
	m_compiled = false;
}

RGTexture RenderGraph::createTexture(const RGTextureDesc& desc) {
	TextureNode& node = m_textures.emplace_back();
	node.desc = desc;
	return { static_cast<uint32_t>(m_textures.size() - 1) };
}

RGTexture RenderGraph::importTexture(const char* name, TextureHandle texture, const TextureDesc& desc) {
	TextureNode& node = m_textures.emplace_back();
	node.desc = { .name = name, .width = desc.width, .height = desc.height, .format = desc.format, .mipLevels = desc.mipLevels,
		.dimension = desc.dimension, .arrayLayers = desc.arrayLayers, .depth = desc.depth };
	node.imported = texture;
	node.importedUsage = desc.usage;
	node.isImported = true;
	return { static_cast<uint32_t>(m_textures.size() - 1) };
}

RGTexture RenderGraph::importSwapchain(uint32_t width, uint32_t height) {
	TextureNode& node = m_textures.emplace_back();
	node.desc = { .name = "Swapchain", .width = width, .height = height, .format = Format::SwapchainColor };
	node.isImported = true;
	node.isSwapchain = true;
	return { static_cast<uint32_t>(m_textures.size() - 1) };
}

RGBuffer RenderGraph::createBuffer(const RGBufferDesc& desc) {
	BufferNode& node = m_buffers.emplace_back();
	node.desc = desc;
	return { static_cast<uint32_t>(m_buffers.size() - 1) };
}

RGBuffer RenderGraph::importBuffer(const char* name, BufferHandle buffer, uint64_t size) {
	BufferNode& node = m_buffers.emplace_back();
	node.desc = { .name = name, .size = size };
	node.imported = buffer;
	node.isImported = true;
	return { static_cast<uint32_t>(m_buffers.size() - 1) };
}

RGTexture RenderGraph::findTexture(std::string_view name) const {
	for (size_t i = 0; i < m_textures.size(); ++i)
		if (name == m_textures[i].desc.name)
			return { static_cast<uint32_t>(i) };
	return {};
}

RenderGraph::PassBuilder RenderGraph::addPass(const char* name, RGPassType type) {
	PassNode& pass = m_passes.emplace_back();
	pass.name = name;
	pass.type = type;
	pass.firstUse = static_cast<uint32_t>(m_uses.size());
	m_compiled = false;
	return PassBuilder(*this, static_cast<uint32_t>(m_passes.size() - 1));
}

void RenderGraph::addUse(uint32_t pass, uint32_t resource, bool buffer, RGAccess access, LoadOp load) {
	CATALYST_CORE_ASSERT(pass + 1 == m_passes.size(), "RenderGraph: pass'ler sırayla tarif edilmeli (önceki pass'e kullanım eklenemez).");
	if (resource >= (buffer ? m_buffers.size() : m_textures.size())) {
		CATALYST_CORE_ERROR("RenderGraph '{0}': '{1}' pass'inde geçersiz {2}.", m_name, m_passes[pass].name, buffer ? "buffer" : "texture");
		return;
	}
	m_uses.push_back({ resource, buffer, access, load });
	++m_passes[pass].useCount;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::use(RGTexture texture, RGAccess access) {
	m_graph.addUse(m_pass, texture.index, false, access);
	return *this;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::use(RGBuffer buffer, RGAccess access) {
	m_graph.addUse(m_pass, buffer.index, true, access);
	return *this;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::color(RGTexture texture, LoadOp load, ClearColor clear, uint32_t mipLevel, uint32_t arrayLayer) {
	PassNode& pass = m_graph.m_passes[m_pass];
	if (pass.colorCount >= MaxColorAttachments) {
		CATALYST_CORE_ERROR("RenderGraph: '{0}' pass'inde en fazla {1} color attachment olabilir.", pass.name, MaxColorAttachments);
		return *this;
	}
	pass.colors[pass.colorCount++] = { .texture = texture, .load = load, .clear = clear, .mipLevel = mipLevel, .arrayLayer = arrayLayer };
	m_graph.addUse(m_pass, texture.index, false, RGAccess::ColorTarget, load);
	return *this;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::depth(RGTexture texture, LoadOp load, float clearDepth, uint32_t mipLevel, uint32_t arrayLayer) {
	PassNode& pass = m_graph.m_passes[m_pass];
	pass.hasDepth = true;
	pass.depth = { .texture = texture, .load = load, .clearDepth = clearDepth, .mipLevel = mipLevel, .arrayLayer = arrayLayer };
	m_graph.addUse(m_pass, texture.index, false, RGAccess::DepthTarget, load);
	return *this;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::depthRead(RGTexture texture, uint32_t mipLevel, uint32_t arrayLayer) {
	PassNode& pass = m_graph.m_passes[m_pass];
	pass.hasDepth = true;
	pass.depth = { .texture = texture, .load = LoadOp::Load, .mipLevel = mipLevel, .arrayLayer = arrayLayer, .readOnly = true };
	m_graph.addUse(m_pass, texture.index, false, RGAccess::DepthRead);
	return *this;
}

RenderGraph::PassBuilder& RenderGraph::PassBuilder::sideEffect() {
	m_graph.m_passes[m_pass].sideEffect = true;
	return *this;
}

void RenderGraph::PassBuilder::execute(RGExecuteFunction function) {
	m_graph.m_passes[m_pass].function = std::move(function);
}

// --- Derleme ---

ResourceState RenderGraph::restingState(const TextureNode& texture) const {
	TextureDesc desc;
	desc.format = texture.desc.format;
	desc.usage = texture.isImported ? texture.importedUsage : texture.usage;
	return getRestingState(desc);
}

void RenderGraph::compile() {
	CATALYST_PROFILE_FUNCTION();
	const auto start = std::chrono::steady_clock::now();
	const auto textureCount = static_cast<uint32_t>(m_textures.size());
	const auto bufferCount = static_cast<uint32_t>(m_buffers.size());
	const uint32_t resourceCount = textureCount + bufferCount;	// slotOf: önce texture'lar, sonra buffer'lar
	const auto passCount = static_cast<uint32_t>(m_passes.size());

	// Tam üzerine yazan hedef: önceki içerik gerekmez (tek mip ve katmanlı texture'ın temizlenmesi ya da DontCare).
	const auto overwrites = [&](const UseNode& use) {
		if (use.buffer || (use.access != RGAccess::ColorTarget && use.access != RGAccess::DepthTarget) || use.load == LoadOp::Load)
			return false;
		const RGTextureDesc& desc = m_textures[use.resource].desc;
		return desc.mipLevels <= 1 && desc.arrayLayers <= 1 && desc.dimension != TextureDimension::Texture3D;
	};

	// 1) Atma: sondan başa. Bir pass, gereken (sonra okunan ya da içe aktarılan) bir kaynağa yazıyorsa gerekir.
	m_needed.assign(resourceCount, 0);
	for (uint32_t i = 0; i < textureCount; ++i)
		m_needed[i] = m_textures[i].isImported ? 1 : 0;
	for (uint32_t i = 0; i < bufferCount; ++i)
		m_needed[textureCount + i] = m_buffers[i].isImported ? 1 : 0;
	for (uint32_t p = passCount; p-- > 0;) {
		PassNode& pass = m_passes[p];
		bool needed = pass.sideEffect;
		for (uint32_t u = pass.firstUse; u < pass.firstUse + pass.useCount && !needed; ++u)
			needed = isWrite(m_uses[u].access) && m_needed[slotOf(m_uses[u])];
		pass.culled = !needed;
		if (!needed)
			continue;
		for (uint32_t u = pass.firstUse; u < pass.firstUse + pass.useCount; ++u)
			if (overwrites(m_uses[u]))
				m_needed[slotOf(m_uses[u])] = 0;
		for (uint32_t u = pass.firstUse; u < pass.firstUse + pass.useCount; ++u)
			if (!overwrites(m_uses[u]))
				m_needed[slotOf(m_uses[u])] = 1;
	}

	// 2) Ömürler ve kullanım bayrakları (yalnızca atılmayan pass'lerden).
	for (TextureNode& texture : m_textures) {
		texture.firstPass = UINT32_MAX;
		texture.lastPass = 0;
		texture.usage = TextureUsage::None;
		texture.physical = UINT32_MAX;
	}
	for (BufferNode& buffer : m_buffers) {
		buffer.firstPass = UINT32_MAX;
		buffer.lastPass = 0;
		buffer.usage = buffer.desc.usage;
	}
	for (uint32_t p = 0; p < passCount; ++p) {
		const PassNode& pass = m_passes[p];
		if (pass.culled)
			continue;
		for (uint32_t u = pass.firstUse; u < pass.firstUse + pass.useCount; ++u) {
			const UseNode& use = m_uses[u];
			if (use.buffer) {
				BufferNode& buffer = m_buffers[use.resource];
				buffer.firstPass = std::min(buffer.firstPass, p);
				buffer.lastPass = p;
				buffer.usage |= bufferUsageOf(use.access);
				continue;
			}
			TextureNode& texture = m_textures[use.resource];
			texture.firstPass = std::min(texture.firstPass, p);
			texture.lastPass = p;
			texture.usage |= usageOf(use.access);
		}
	}

	// 3) Fiziksel yuvalar: aynı tanımlı geçici texture'lar, ömürleri çakışmıyorsa aynı yuvayı paylaşır (ilk kullanım sırasıyla).
	m_physical.clear();
	for (uint32_t p = 0; p < passCount; ++p) {
		for (uint32_t t = 0; t < textureCount; ++t) {
			TextureNode& texture = m_textures[t];
			if (texture.isImported || texture.firstPass != p)
				continue;
			if (texture.usage == TextureUsage::None)
				texture.usage = TextureUsage::Sampled;	// yalnızca graph dışı kod kullanıyor
			TextureDesc desc;
			desc.width = texture.desc.width;
			desc.height = texture.desc.height;
			desc.mipLevels = texture.desc.mipLevels;
			desc.format = texture.desc.format;
			desc.usage = texture.usage;
			desc.dimension = texture.desc.dimension;
			desc.arrayLayers = texture.desc.arrayLayers;
			desc.depth = texture.desc.depth;
			for (uint32_t slot = 0; slot < m_physical.size(); ++slot) {
				if (m_physical[slot].lastPass < p && sameShape(m_physical[slot].desc, desc)) {
					texture.physical = slot;
					break;
				}
			}
			if (texture.physical == UINT32_MAX) {
				texture.physical = static_cast<uint32_t>(m_physical.size());
				m_physical.push_back({ desc, 0 });
			}
			m_physical[texture.physical].lastPass = texture.lastPass;
		}
	}

	// 4) Store op'lar: sonra kullanılan ya da içe aktarılan hedef saklanır.
	for (uint32_t p = 0; p < passCount; ++p) {
		PassNode& pass = m_passes[p];
		const auto storeOf = [&](const Attachment& attachment) {
			const TextureNode& texture = m_textures[attachment.texture.index];
			return texture.isImported || texture.lastPass > p ? StoreOp::Store : StoreOp::DontCare;
		};
		for (uint32_t c = 0; c < pass.colorCount; ++c)
			pass.colors[c].store = storeOf(pass.colors[c]);
		if (pass.hasDepth)
			pass.depth.store = storeOf(pass.depth);
	}

	// 5) Geçişler: her pass'ten önce, kullandığı kaynaklar gereken duruma.
	m_states.assign(resourceCount, ResourceState::Undefined);
	m_written.assign(resourceCount, 0);
	for (uint32_t t = 0; t < textureCount; ++t)
		if (m_textures[t].isImported && !m_textures[t].isSwapchain)
			m_states[t] = restingState(m_textures[t]);
	for (uint32_t b = 0; b < bufferCount; ++b)
		if (m_buffers[b].isImported)
			m_states[textureCount + b] = ResourceState::ShaderRead;
	m_transitions.clear();
	for (uint32_t p = 0; p < passCount; ++p) {
		PassNode& pass = m_passes[p];
		pass.firstTransition = static_cast<uint32_t>(m_transitions.size());
		pass.transitionCount = 0;
		if (pass.culled)
			continue;
		const uint32_t useEnd = pass.firstUse + pass.useCount;
		for (uint32_t u = pass.firstUse; u < useEnd; ++u) {
			const UseNode& use = m_uses[u];
			const uint32_t slot = slotOf(use);
			if (!use.buffer && m_textures[use.resource].isSwapchain)
				continue;
			// Aynı kaynağın bu pass'teki ilk kullanımında bütün kullanımları birleştirilir (salt okunur derinlik + örnekleme).
			bool seen = false;
			for (uint32_t v = pass.firstUse; v < u && !seen; ++v)
				seen = slotOf(m_uses[v]) == slot;
			if (seen)
				continue;
			const bool imported = use.buffer ? m_buffers[use.resource].isImported : m_textures[use.resource].isImported;
			const ResourceState resting = use.buffer ? ResourceState::ShaderRead : restingState(m_textures[use.resource]);
			ResourceState required = ResourceState::Undefined;
			bool writes = false;
			for (uint32_t v = u; v < useEnd; ++v) {
				if (slotOf(m_uses[v]) != slot)
					continue;
				ResourceState state = ResourceState::Undefined;
				switch (m_uses[v].access) {
				case RGAccess::Sampled:       state = ResourceState::ShaderRead; break;
				case RGAccess::StorageRead:
				case RGAccess::StorageWrite:  state = ResourceState::StorageReadWrite; break;
				case RGAccess::ColorTarget:   state = ResourceState::ColorAttachment; break;
				case RGAccess::DepthTarget:   state = ResourceState::DepthAttachment; break;
				case RGAccess::DepthRead:     state = ResourceState::DepthRead; break;
				case RGAccess::Indirect:      state = ResourceState::IndirectArgument; break;
				case RGAccess::External:
				case RGAccess::ExternalWrite: state = resting; break;
				}
				writes |= isWrite(m_uses[v].access);
				if (required == ResourceState::Undefined || (state == ResourceState::DepthRead && required == ResourceState::ShaderRead))
					required = state;
				else if (required != state && !(required == ResourceState::DepthRead && state == ResourceState::ShaderRead))
					CATALYST_CORE_ERROR("RenderGraph '{0}': '{1}' pass'i '{2}' kaynağını iki uyumsuz şekilde kullanıyor.", m_name, pass.name, resourceName(use));
			}
			const ResourceState current = m_states[slot];
			if (current == ResourceState::Undefined && !imported && !writes)
				CATALYST_CORE_WARN("RenderGraph '{0}': '{1}' geçici kaynağı '{2}' pass'inde yazılmadan okunuyor.", m_name, resourceName(use), pass.name);
			// Geçici buffer'ın ilk kullanımı dinlenme durumundaysa (fillBuffer gibi kendi bariyerini koyan graph dışı kod) geçiş gerekmez.
			const bool freshBuffer = use.buffer && current == ResourceState::Undefined && required == resting;
			if (!freshBuffer && (current != required || (isWritableState(required) && (m_written[slot] || writes)))) {
				m_transitions.push_back({ use.resource, use.buffer, current, required });
				++pass.transitionCount;
			}
			m_states[slot] = required;
			m_written[slot] = writes ? 1 : 0;
		}
	}
	// İçe aktarılanlar dinlenme durumuna döner.
	m_finalTransitions.clear();
	for (uint32_t t = 0; t < textureCount; ++t) {
		const TextureNode& texture = m_textures[t];
		if (!texture.isImported || texture.isSwapchain)
			continue;
		const ResourceState resting = restingState(texture);
		if (m_states[t] != resting)
			m_finalTransitions.push_back({ t, false, m_states[t], resting });
	}
	for (uint32_t b = 0; b < bufferCount; ++b) {
		const ResourceState state = m_states[textureCount + b];
		if (m_buffers[b].isImported && state != ResourceState::ShaderRead)
			m_finalTransitions.push_back({ b, true, state, ResourceState::ShaderRead });
	}

	m_compiled = true;
	m_compileMilliseconds = millisecondsSince(start);
	buildReport();
}

void RenderGraph::buildReport() {
	RenderGraphReport& report = m_report;
	report.name = m_name;
	report.passes.clear();
	report.uses.clear();
	report.textures.clear();
	report.barriers = static_cast<uint32_t>(m_transitions.size() + m_finalTransitions.size());
	for (const PassNode& pass : m_passes) {
		report.passes.push_back({ pass.name, pass.type, pass.culled, pass.sideEffect, static_cast<uint32_t>(report.uses.size()), pass.useCount,
			pass.transitionCount });
		for (uint32_t u = pass.firstUse; u < pass.firstUse + pass.useCount; ++u)
			report.uses.push_back({ m_uses[u].resource, m_uses[u].buffer, m_uses[u].access });
	}
	report.physicalTextures = static_cast<uint32_t>(m_physical.size());
	report.transientBytes = 0;
	for (const PhysicalSlot& slot : m_physical)
		report.transientBytes += textureBytes(slot.desc);
	for (const TextureNode& texture : m_textures) {
		RenderGraphReport::Texture entry;
		entry.name = texture.desc.name;
		entry.width = texture.desc.width;
		entry.height = texture.desc.height;
		entry.format = texture.desc.format;
		entry.dimension = texture.desc.dimension;
		entry.depth = texture.desc.depth;
		entry.usage = texture.isImported ? texture.importedUsage : texture.usage;
		entry.imported = texture.isImported;
		entry.swapchain = texture.isSwapchain;
		entry.used = texture.firstPass != UINT32_MAX;
		entry.firstPass = entry.used ? texture.firstPass : 0;
		entry.lastPass = texture.lastPass;
		entry.physical = texture.physical;
		if (!texture.isSwapchain && entry.used) {
			TextureDesc desc;
			desc.width = texture.desc.width;
			desc.height = texture.desc.height;
			desc.mipLevels = texture.desc.mipLevels;
			desc.format = texture.desc.format;
			desc.dimension = texture.desc.dimension;
			desc.arrayLayers = texture.desc.arrayLayers;
			desc.depth = texture.desc.depth;
			entry.bytes = textureBytes(desc);
		}
		report.textures.push_back(entry);
	}
	report.buffers.clear();
	for (const BufferNode& buffer : m_buffers) {
		RenderGraphReport::Buffer entry;
		entry.name = buffer.desc.name;
		entry.size = buffer.desc.size;
		entry.usage = buffer.usage;
		entry.imported = buffer.isImported;
		entry.used = buffer.firstPass != UINT32_MAX;
		entry.firstPass = entry.used ? buffer.firstPass : 0;
		entry.lastPass = buffer.lastPass;
		if (entry.used && !buffer.isImported)
			report.transientBytes += buffer.desc.size;
		report.buffers.push_back(entry);
	}
	report.cpuMilliseconds = m_compileMilliseconds;
}

std::span<const RenderGraph::Transition> RenderGraph::getTransitions(uint32_t pass) const {
	if (pass >= m_passes.size())
		return {};
	return std::span(m_transitions).subspan(m_passes[pass].firstTransition, m_passes[pass].transitionCount);
}

std::span<const RenderGraph::Transition> RenderGraph::getFinalTransitions() const {
	return m_finalTransitions;
}

StoreOp RenderGraph::getStoreOp(uint32_t pass, RGTexture texture) const {
	const PassNode& node = m_passes[pass];
	for (uint32_t c = 0; c < node.colorCount; ++c)
		if (node.colors[c].texture == texture)
			return node.colors[c].store;
	if (node.hasDepth && node.depth.texture == texture)
		return node.depth.store;
	return StoreOp::DontCare;
}

// --- Çalıştırma ---

void RenderGraph::execute(CommandList& commandList, RenderGraphPool& pool) {
	CATALYST_PROFILE_FUNCTION();
	if (!m_compiled)
		compile();
	// Süreler üçe ayrılır: graph'ın kendi işi (havuz, bariyerlerin ve hedeflerin hazırlanması), RHI çağrıları (bariyerler,
	// beginRendering/endRendering, GPU zaman aralıkları) ve pass'lerin kendi kayıtları (hiçbirine sayılmaz).
	using Clock = std::chrono::steady_clock;
	Clock::time_point mark = Clock::now();
	double own = 0.0, rhi = 0.0;
	const auto lap = [&](double& bucket) {
		const Clock::time_point now = Clock::now();
		bucket += std::chrono::duration<double, std::milli>(now - mark).count();
		mark = now;
	};

	std::optional<ScopedGpuZone> graphZone(std::in_place, commandList, m_name);
	lap(rhi);
	// Fiziksel texture'lar: içe aktarılanlar kendileri, geçiciler havuzdan (yuva başına bir texture).
	m_physicalTextures.resize(m_physical.size());
	for (size_t slot = 0; slot < m_physical.size(); ++slot) {
		const char* name = "Transient";
		for (const TextureNode& texture : m_textures) {
			if (texture.physical == slot) {
				name = texture.desc.name;
				break;
			}
		}
		m_physicalTextures[slot] = pool.acquire(m_physical[slot].desc, name);
	}
	for (TextureNode& texture : m_textures) {
		if (texture.isImported)
			texture.resolved = texture.imported;
		else
			texture.resolved = texture.physical != UINT32_MAX ? m_physicalTextures[texture.physical] : TextureHandle();
	}
	// Buffer'lar paylaşılmaz: kullanılan her geçici buffer havuzdan.
	for (BufferNode& buffer : m_buffers) {
		if (buffer.isImported)
			buffer.resolved = buffer.imported;
		else
			buffer.resolved = buffer.firstPass != UINT32_MAX ? pool.acquireBuffer(buffer.desc.size, buffer.usage, buffer.desc.name) : BufferHandle();
	}

	const auto flush = [&](std::span<const Transition> transitions) {
		if (transitions.empty())
			return;
		m_barrierScratch.clear();
		m_bufferBarrierScratch.clear();
		for (const Transition& transition : transitions) {
			if (transition.buffer)
				m_bufferBarrierScratch.push_back({ m_buffers[transition.resource].resolved, transition.before, transition.after });
			else
				m_barrierScratch.push_back({ m_textures[transition.resource].resolved, transition.before, transition.after });
		}
		lap(own);
		commandList.barrier(m_barrierScratch, m_bufferBarrierScratch);
		lap(rhi);
	};

	RGContext context(commandList, *this);
	for (uint32_t p = 0; p < m_passes.size(); ++p) {
		PassNode& pass = m_passes[p];
		if (pass.culled)
			continue;
		lap(own);
		std::optional<ScopedGpuZone> zone(std::in_place, commandList, pass.name);
		lap(rhi);
		flush(getTransitions(p));
		const bool graphics = pass.type == RGPassType::Graphics;
		if (graphics) {
			RenderingInfo& info = m_renderingInfo;
			info.colorAttachments.clear();
			bool swapchain = false;
			for (uint32_t c = 0; c < pass.colorCount; ++c) {
				const Attachment& attachment = pass.colors[c];
				const TextureNode& texture = m_textures[attachment.texture.index];
				swapchain |= texture.isSwapchain;
				info.colorAttachments.push_back({ .texture = texture.resolved, .loadOp = attachment.load, .storeOp = attachment.store,
					.clearColor = attachment.clear, .mipLevel = attachment.mipLevel, .arrayLayer = attachment.arrayLayer });
			}
			info.hasDepth = pass.hasDepth;
			if (pass.hasDepth) {
				const Attachment& attachment = pass.depth;
				info.depthAttachment = { .texture = m_textures[attachment.texture.index].resolved, .loadOp = attachment.load, .storeOp = attachment.store,
					.clearDepth = attachment.clearDepth, .mipLevel = attachment.mipLevel, .arrayLayer = attachment.arrayLayer, .readOnly = attachment.readOnly };
			}
			// Swapchain'in durumlarını backend yönetir; texture hedefleri bariyerlerle zaten attachment durumunda.
			info.manualStates = !swapchain;
			lap(own);
			commandList.beginRendering(info);
			lap(rhi);
		}
		if (pass.function)
			pass.function(context);
		mark = Clock::now();
		if (graphics)
			commandList.endRendering();
		zone.reset();
		lap(rhi);
	}
	flush(m_finalTransitions);
	pool.releaseAll();
	lap(own);
	graphZone.reset();
	lap(rhi);
	m_report.cpuMilliseconds = m_compileMilliseconds + own;
	m_report.rhiMilliseconds = rhi;
}
