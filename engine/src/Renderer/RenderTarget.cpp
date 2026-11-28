#include "Renderer/RenderTarget.h"
#include "RHI/RHIDevice.h"

using namespace Catalyst;

bool RenderTarget::resize(RHI::Device& device, uint32_t width, uint32_t height) {
	if (width == 0 || height == 0)
		return false;
	if (isValid() && width == m_width && height == m_height)
		return false;

	destroy(device);
	m_width = width;
	m_height = height;
	// İçerik her frame yeniden çizildiği için cihaz yeniden kurulunca tutulacak bir şey yok.
	m_color = device.createTexture({
		.width = width,
		.height = height,
		.format = m_desc.colorFormat,
		.usage = RHI::TextureUsage::ColorAttachment | RHI::TextureUsage::Sampled,
		.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
		.debugName = m_desc.name + ".Color",
	});
	if (m_desc.depthFormat != RHI::Format::Unknown) {
		m_depth = device.createTexture({
			.width = width,
			.height = height,
			.format = m_desc.depthFormat,
			.usage = RHI::TextureUsage::DepthStencilAttachment,
			.recreatePolicy = RHI::RecreatePolicy::OwnerReuploads,
			.debugName = m_desc.name + ".Depth",
		});
	}
	return true;
}

void RenderTarget::destroy(RHI::Device& device) {
	device.destroyTexture(m_color);
	device.destroyTexture(m_depth);
	m_color = {};
	m_depth = {};
	m_width = m_height = 0;
}

RHI::RenderingInfo RenderTarget::makeRenderingInfo(const RHI::ClearColor& clearColor) const {
	RHI::RenderingInfo info;
	info.colorAttachments = { { .texture = m_color, .loadOp = RHI::LoadOp::Clear, .clearColor = clearColor } };
	info.hasDepth = m_depth.isValid();
	info.depthAttachment = { .texture = m_depth, .loadOp = RHI::LoadOp::Clear, .storeOp = RHI::StoreOp::DontCare };
	return info;
}
