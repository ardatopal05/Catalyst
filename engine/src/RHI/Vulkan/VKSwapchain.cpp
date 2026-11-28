// windows.h yalnızca bu dosyada (yüzey için HINSTANCE); volk'un kendi Win32 tanımlarıyla uyumlu.
#ifndef WIN32_LEAN_AND_MEAN
	#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
	#define NOMINMAX
#endif
#include <windows.h>

#include "RHI/Vulkan/VKSwapchain.h"
#include "Core/Log/EngineLog.h"

#include <algorithm>
#include <limits>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	VkPresentModeKHR choosePresentMode(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, bool vsync) {
		if (vsync)
			return VK_PRESENT_MODE_FIFO_KHR;	// her zaman desteklenir
		uint32_t count = 0;
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &count, nullptr);
		std::vector<VkPresentModeKHR> modes(count);
		vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &count, modes.data());
		// vsync kapalı: GL'in swap interval 0'ı gibi beklemesiz (IMMEDIATE); yoksa yırtılmasız ama beklemesiz MAILBOX.
		for (VkPresentModeKHR preferred : { VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR })
			if (std::find(modes.begin(), modes.end(), preferred) != modes.end())
				return preferred;
		return VK_PRESENT_MODE_FIFO_KHR;
	}

	const char* presentModeName(VkPresentModeKHR mode) {
		switch (mode) {
		case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
		case VK_PRESENT_MODE_MAILBOX_KHR:   return "MAILBOX";
		case VK_PRESENT_MODE_FIFO_KHR:      return "FIFO";
		default:                            return "diğer";
		}
	}
}

bool VKSwapchain::createSurface(VkInstance instance, void* nativeWindowHandle, VkSurfaceKHR& surface) {
	VkWin32SurfaceCreateInfoKHR createInfo{ VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
	createInfo.hinstance = GetModuleHandleW(nullptr);
	createInfo.hwnd = static_cast<HWND>(nativeWindowHandle);
	return Vulkan::check(vkCreateWin32SurfaceKHR(instance, &createInfo, nullptr, &surface), "vkCreateWin32SurfaceKHR");
}

VkSurfaceFormatKHR VKSwapchain::chooseFormat(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface) {
	uint32_t count = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, nullptr);
	std::vector<VkSurfaceFormatKHR> formats(count);
	vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, formats.data());
	if (formats.empty() || (formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED))
		return { VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
	// sRGB kodlamasını composite pass'i yapar (GL ile aynı): swapchain UNorm olmalı.
	for (VkFormat preferred : { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM }) {
		for (const VkSurfaceFormatKHR& format : formats)
			if (format.format == preferred && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
				return format;
	}
	CATALYST_CORE_WARN("Vulkan: yüzey 8 bit UNorm format sunmuyor; ilk format kullanılıyor ({0}).", static_cast<int>(formats[0].format));
	return formats[0];
}

bool VKSwapchain::create(const CreateInfo& info) {
	m_device = info.device;
	VkSurfaceCapabilitiesKHR capabilities{};
	if (!Vulkan::check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(info.physicalDevice, info.surface, &capabilities), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
		return false;

	VkExtent2D extent = capabilities.currentExtent;
	if (extent.width == std::numeric_limits<uint32_t>::max()) {
		extent.width = std::clamp(info.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
		extent.height = std::clamp(info.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
	}
	if (extent.width == 0 || extent.height == 0) {
		destroy();	// küçültülmüş pencere: swapchain yok, geri açılınca yeniden oluşturulur
		return false;
	}

	m_format = chooseFormat(info.physicalDevice, info.surface);
	m_presentMode = choosePresentMode(info.physicalDevice, info.surface, info.vsync);

	uint32_t imageCount = std::max(capabilities.minImageCount + 1, 3u);
	if (capabilities.maxImageCount > 0)
		imageCount = std::min(imageCount, capabilities.maxImageCount);

	VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	if (!(capabilities.supportedCompositeAlpha & compositeAlpha)) {
		for (VkCompositeAlphaFlagBitsKHR candidate : { VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR })
			if (capabilities.supportedCompositeAlpha & candidate) { compositeAlpha = candidate; break; }
	}

	// Ekran görüntüsü / render testleri için kopyalanabilir olsun (destekleniyorsa).
	VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	usage |= capabilities.supportedUsageFlags & (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);

	VkSwapchainCreateInfoKHR createInfo{ VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
	createInfo.surface = info.surface;
	createInfo.minImageCount = imageCount;
	createInfo.imageFormat = m_format.format;
	createInfo.imageColorSpace = m_format.colorSpace;
	createInfo.imageExtent = extent;
	createInfo.imageArrayLayers = 1;
	createInfo.imageUsage = usage;
	createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	createInfo.preTransform = capabilities.currentTransform;
	createInfo.compositeAlpha = compositeAlpha;
	createInfo.presentMode = m_presentMode;
	createInfo.clipped = VK_TRUE;
	createInfo.oldSwapchain = m_swapchain;

	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	const VkResult result = vkCreateSwapchainKHR(m_device, &createInfo, nullptr, &swapchain);
	// Eski swapchain'in görüntüleri artık kullanılmayacak (çağıran GPU'nun boşaldığını garanti eder).
	destroy();
	if (!Vulkan::check(result, "vkCreateSwapchainKHR"))
		return false;
	m_device = info.device;
	m_swapchain = swapchain;
	m_extent = extent;

	uint32_t count = 0;
	vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, nullptr);
	m_images.resize(count);
	vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, m_images.data());

	m_views.resize(count, VK_NULL_HANDLE);
	m_renderFinished.resize(count, VK_NULL_HANDLE);
	for (uint32_t i = 0; i < count; ++i) {
		VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		viewInfo.image = m_images[i];
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = m_format.format;
		viewInfo.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
		VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		if (!Vulkan::check(vkCreateImageView(m_device, &viewInfo, nullptr, &m_views[i]), "vkCreateImageView (swapchain)")
			|| !Vulkan::check(vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &m_renderFinished[i]), "vkCreateSemaphore (swapchain)")) {
			destroy();
			return false;
		}
	}

	CATALYST_CORE_TRACE("Vulkan: swapchain {0}x{1}, {2} görüntü, {3}", m_extent.width, m_extent.height, count, presentModeName(m_presentMode));
	return true;
}

void VKSwapchain::destroyImageResources() {
	for (VkImageView view : m_views)
		if (view) vkDestroyImageView(m_device, view, nullptr);
	for (VkSemaphore semaphore : m_renderFinished)
		if (semaphore) vkDestroySemaphore(m_device, semaphore, nullptr);
	m_views.clear();
	m_renderFinished.clear();
	m_images.clear();
}

void VKSwapchain::destroy() {
	if (!m_device)
		return;
	destroyImageResources();
	if (m_swapchain) {
		vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
		m_swapchain = VK_NULL_HANDLE;
	}
	m_extent = {};
}
