#pragma once
#include "RHI/Vulkan/VKCommon.h"

#include <cstdint>
#include <vector>

namespace Catalyst::RHI {

	// Bir pencere yüzeyinin swapchain'i (Vulkan backend'inin iç nesnesi). Pencere başına bir tane; çoklu pencere
	// (ImGui viewport'ları, editör) Faz 7'de RHI'nin public Swapchain nesnesine dönüşecek.
	//
	// Her görüntünün kendi "çizim bitti" semaforu vardır: present o görüntü yeniden alınana kadar semaforu bekler,
	// frame yuvası başına semafor kullanmak (görüntü sayısı > frame sayısı) aynı semaforu erken yeniden kullanır.
	class VKSwapchain {
	public:
		struct CreateInfo {
			VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
			VkDevice device = VK_NULL_HANDLE;
			VkSurfaceKHR surface = VK_NULL_HANDLE;
			uint32_t width = 0, height = 0;	// yüzey boyutu bildirmiyorsa kullanılır
			bool vsync = true;
		};

		VKSwapchain() = default;
		~VKSwapchain() { destroy(); }
		VKSwapchain(const VKSwapchain&) = delete;
		VKSwapchain& operator=(const VKSwapchain&) = delete;

		// Swapchain'i (yeniden) oluşturur; varsa eskisi yenisine devredilip yıkılır (GPU onu kullanmıyor olmalı).
		// Yüzey 0x0 ise (pencere küçültülmüş) swapchain olmadan false döner.
		bool create(const CreateInfo& info);
		void destroy();

		bool isValid() const { return m_swapchain != VK_NULL_HANDLE; }
		VkSwapchainKHR get() const { return m_swapchain; }
		VkFormat getFormat() const { return m_format.format; }
		VkExtent2D getExtent() const { return m_extent; }
		VkPresentModeKHR getPresentMode() const { return m_presentMode; }
		uint32_t getImageCount() const { return static_cast<uint32_t>(m_images.size()); }
		VkImage getImage(uint32_t index) const { return m_images[index]; }
		VkImageView getView(uint32_t index) const { return m_views[index]; }
		VkSemaphore getRenderFinished(uint32_t index) const { return m_renderFinished[index]; }

		// Yüzeyin desteklediği formatlardan seçilen (UNorm 8 bit, tercihen BGRA). Swapchain olmadan da bilinir.
		static VkSurfaceFormatKHR chooseFormat(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface);
		// İşletim sistemi penceresinin (Windows: HWND) Vulkan yüzeyi.
		static bool createSurface(VkInstance instance, void* nativeWindowHandle, VkSurfaceKHR& surface);
	private:
		void destroyImageResources();

		VkDevice m_device = VK_NULL_HANDLE;
		VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
		VkSurfaceFormatKHR m_format{};
		VkExtent2D m_extent{};
		VkPresentModeKHR m_presentMode = VK_PRESENT_MODE_FIFO_KHR;
		std::vector<VkImage> m_images;
		std::vector<VkImageView> m_views;
		std::vector<VkSemaphore> m_renderFinished;
	};
}
