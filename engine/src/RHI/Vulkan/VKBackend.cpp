#include "RHI/Vulkan/VKBackend.h"
#include "RHI/RHIDevice.h"
#include "Core/FileSystem/FileSystem.h"
#include "Core/Log/EngineLog.h"
#include "Core/Profiler.h"
#include "Platform/Window.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <numeric>
#include <optional>

using namespace Catalyst;
using namespace Catalyst::RHI;

namespace {
	constexpr const char* ValidationLayerName = "VK_LAYER_KHRONOS_validation";
	constexpr uint64_t StagingChunkSize = 8ull * 1024 * 1024;
	constexpr uint64_t FallbackUniformBufferSize = 64ull * 1024;
	constexpr uint32_t DescriptorPoolMaxSets = 256;

	// Ortam değişkeni: "1/true/on" -> true, "0/false/off" -> false, yoksa nullopt.
	std::optional<bool> environmentFlag(const char* name) {
		char* value = nullptr;
		size_t length = 0;
		if (_dupenv_s(&value, &length, name) != 0 || !value)
			return std::nullopt;
		const std::string text(value);
		std::free(value);
		if (text == "1" || text == "true" || text == "on")
			return true;
		if (text == "0" || text == "false" || text == "off")
			return false;
		return std::nullopt;
	}

	VKAPI_ATTR VkBool32 VKAPI_CALL onDebugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT,
		const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
		const char* message = (data && data->pMessage) ? data->pMessage : "";
		// Yükleyicinin makinedeki katmanlarla ilgili bildirimleri (ör. aynı overlay katmanının iki kaydı) validation
		// mesajı değil: yalnızca trace.
		if (data && data->pMessageIdName && std::strcmp(data->pMessageIdName, "Loader Message") == 0
			&& !(severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)) {
			CATALYST_CORE_TRACE("Vulkan yükleyici: {0}", message);
			return VK_FALSE;
		}
		if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
			CATALYST_CORE_ERROR("Vulkan: {0}", message);
		else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
			CATALYST_CORE_WARN("Vulkan: {0}", message);
		return VK_FALSE;
	}

	VkDebugUtilsMessengerCreateInfoEXT messengerCreateInfo() {
		VkDebugUtilsMessengerCreateInfoEXT info{ VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
		info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
		info.pfnUserCallback = onDebugMessage;
		return info;
	}

	bool hasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
		return std::any_of(extensions.begin(), extensions.end(), [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
	}

	std::vector<VkExtensionProperties> instanceExtensions(const char* layer) {
		uint32_t count = 0;
		vkEnumerateInstanceExtensionProperties(layer, &count, nullptr);
		std::vector<VkExtensionProperties> extensions(count);
		vkEnumerateInstanceExtensionProperties(layer, &count, extensions.data());
		return extensions;
	}

	const char* vendorName(uint32_t vendorID) {
		switch (vendorID) {
		case 0x10DE: return "NVIDIA";
		case 0x1002: return "AMD";
		case 0x8086: return "Intel";
		case 0x13B5: return "ARM";
		case 0x5143: return "Qualcomm";
		case 0x10005: return "Mesa";
		default: return "bilinmeyen üretici";
		}
	}

	std::string versionString(uint32_t version) {
		return std::format("{}.{}.{}", VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version), VK_API_VERSION_PATCH(version));
	}

	uint64_t alignUp(uint64_t value, uint64_t alignment) {
		return (value + alignment - 1) / alignment * alignment;
	}

	VkPrimitiveTopology toVk(PrimitiveTopology topology) {
		switch (topology) {
		case PrimitiveTopology::TriangleList:  return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		case PrimitiveTopology::TriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		case PrimitiveTopology::LineList:      return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
		case PrimitiveTopology::LineStrip:     return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
		case PrimitiveTopology::PointList:     return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
		}
		return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	}

	VkCullModeFlags toVk(CullMode mode) {
		switch (mode) {
		case CullMode::None:  return VK_CULL_MODE_NONE;
		case CullMode::Front: return VK_CULL_MODE_FRONT_BIT;
		case CullMode::Back:  return VK_CULL_MODE_BACK_BIT;
		}
		return VK_CULL_MODE_BACK_BIT;
	}

	VkCompareOp toVk(CompareOp op) {
		switch (op) {
		case CompareOp::Never:          return VK_COMPARE_OP_NEVER;
		case CompareOp::Less:           return VK_COMPARE_OP_LESS;
		case CompareOp::Equal:          return VK_COMPARE_OP_EQUAL;
		case CompareOp::LessOrEqual:    return VK_COMPARE_OP_LESS_OR_EQUAL;
		case CompareOp::Greater:        return VK_COMPARE_OP_GREATER;
		case CompareOp::NotEqual:       return VK_COMPARE_OP_NOT_EQUAL;
		case CompareOp::GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
		case CompareOp::Always:         return VK_COMPARE_OP_ALWAYS;
		}
		return VK_COMPARE_OP_LESS;
	}

	VkBlendFactor toVk(BlendFactor factor) {
		switch (factor) {
		case BlendFactor::Zero:             return VK_BLEND_FACTOR_ZERO;
		case BlendFactor::One:              return VK_BLEND_FACTOR_ONE;
		case BlendFactor::SrcAlpha:         return VK_BLEND_FACTOR_SRC_ALPHA;
		case BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case BlendFactor::DstAlpha:         return VK_BLEND_FACTOR_DST_ALPHA;
		case BlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case BlendFactor::SrcColor:         return VK_BLEND_FACTOR_SRC_COLOR;
		case BlendFactor::OneMinusSrcColor: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
		}
		return VK_BLEND_FACTOR_ONE;
	}

	VkBlendOp toVk(BlendOp op) {
		switch (op) {
		case BlendOp::Add:             return VK_BLEND_OP_ADD;
		case BlendOp::Subtract:        return VK_BLEND_OP_SUBTRACT;
		case BlendOp::ReverseSubtract: return VK_BLEND_OP_REVERSE_SUBTRACT;
		case BlendOp::Min:             return VK_BLEND_OP_MIN;
		case BlendOp::Max:             return VK_BLEND_OP_MAX;
		}
		return VK_BLEND_OP_ADD;
	}

	VkFilter toVk(Filter filter) { return filter == Filter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; }

	VkSamplerAddressMode toVk(AddressMode mode) {
		switch (mode) {
		case AddressMode::Repeat:         return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		case AddressMode::MirroredRepeat: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
		case AddressMode::ClampToEdge:    return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		case AddressMode::ClampToBorder:  return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
		}
		return VK_SAMPLER_ADDRESS_MODE_REPEAT;
	}
}

// --- Fabrikalar ---

void Catalyst::RHI::applyVulkanWindowHints() {
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
}

bool Catalyst::RHI::isVulkanAvailable() {
	static const bool available = [] {
		if (volkInitialize() != VK_SUCCESS)
			return false;
		return volkGetInstanceVersion() >= VK_API_VERSION_1_3;
	}();
	return available;
}

std::unique_ptr<Backend> Catalyst::RHI::createVulkanBackend(Device& device, Window& window) {
	auto backend = std::make_unique<VKBackend>(device, window);
	if (!backend->isValid())
		return nullptr;
	return backend;
}

VKResourceSet::~VKResourceSet() {
	if (backend)
		backend->freeDescriptorSets(*this);
}

// --- Kurulum ---

VKBackend::VKBackend(Device& device, Window& window) : m_rhiDevice(device) {
	CATALYST_PROFILE_FUNCTION();
	if (!createInstance() || !createSurface(window) || !selectPhysicalDevice() || !createLogicalDevice() || !createAllocator()
		|| !createFrameResources())
		return;
	loadPipelineCache();
	m_swapchainFormat = Vulkan::fromVkFormat(VKSwapchain::chooseFormat(m_physicalDevice, m_surface).format);
	if (m_swapchainFormat == Format::Unknown) {
		CATALYST_CORE_ERROR("Vulkan: yüzeyin swapchain formatı desteklenmiyor.");
		return;
	}
	m_commandList = std::make_unique<VKCommandList>(device, *this);
	if (!createDefaultResources())
		return;
	m_valid = true;
}

bool VKBackend::createInstance() {
	if (!isVulkanAvailable()) {
		CATALYST_CORE_ERROR("Vulkan: yükleyici (vulkan-1.dll) bulunamadı ya da Vulkan 1.3 desteklenmiyor.");
		return false;
	}

	const std::vector<VkExtensionProperties> available = instanceExtensions(nullptr);
	std::vector<const char*> extensions = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
	for (const char* required : extensions) {
		if (!hasExtension(available, required)) {
			CATALYST_CORE_ERROR("Vulkan: gerekli instance eklentisi yok: {0}", required);
			return false;
		}
	}
	m_debugUtils = hasExtension(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	if (m_debugUtils)
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

	// Validation: Debug'da açık; CATALYST_VULKAN_VALIDATION=0/1 ile değiştirilebilir. Katman Vulkan SDK ile gelir.
#ifdef CATALYST_DEBUG
	const bool wantValidation = environmentFlag("CATALYST_VULKAN_VALIDATION").value_or(true);
#else
	const bool wantValidation = environmentFlag("CATALYST_VULKAN_VALIDATION").value_or(false);
#endif
	std::vector<const char*> layers;
	bool validationFeatures = false;
	if (wantValidation) {
		uint32_t layerCount = 0;
		vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
		std::vector<VkLayerProperties> availableLayers(layerCount);
		vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data());
		const bool found = std::any_of(availableLayers.begin(), availableLayers.end(),
			[](const VkLayerProperties& layer) { return std::strcmp(layer.layerName, ValidationLayerName) == 0; });
		if (found && m_debugUtils) {
			layers.push_back(ValidationLayerName);
			m_validation = true;
			if (hasExtension(instanceExtensions(ValidationLayerName), VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME)) {
				extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
				validationFeatures = true;
			}
		}
		else {
			CATALYST_CORE_WARN("Vulkan: validation katmanı ({0}) bulunamadı; Vulkan SDK kurulu değil olabilir. Validation kapalı.", ValidationLayerName);
		}
	}

	VkApplicationInfo applicationInfo{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
	applicationInfo.pApplicationName = "Catalyst";
	applicationInfo.pEngineName = "Catalyst";
	applicationInfo.engineVersion = VK_MAKE_API_VERSION(0, 0, 4, 0);
	applicationInfo.apiVersion = VK_API_VERSION_1_3;

	VkInstanceCreateInfo createInfo{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	createInfo.pApplicationInfo = &applicationInfo;
	createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
	createInfo.ppEnabledExtensionNames = extensions.data();
	createInfo.enabledLayerCount = static_cast<uint32_t>(layers.size());
	createInfo.ppEnabledLayerNames = layers.data();

	// Instance oluşturma/yıkma sırasındaki mesajlar da yakalansın.
	VkDebugUtilsMessengerCreateInfoEXT messengerInfo = messengerCreateInfo();
	// Senkronizasyon doğrulaması (bariyer hataları): Debug + validation'da açık; CATALYST_VULKAN_SYNC_VALIDATION=0 ile kapanır.
	const VkValidationFeatureEnableEXT enabledFeatures[] = { VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT };
	VkValidationFeaturesEXT features{ VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT };
	features.enabledValidationFeatureCount = 1;
	features.pEnabledValidationFeatures = enabledFeatures;
	bool syncValidation = false;
	if (m_validation) {
		createInfo.pNext = &messengerInfo;
#ifdef CATALYST_DEBUG
		syncValidation = validationFeatures && environmentFlag("CATALYST_VULKAN_SYNC_VALIDATION").value_or(true);
#else
		syncValidation = validationFeatures && environmentFlag("CATALYST_VULKAN_SYNC_VALIDATION").value_or(false);
#endif
		if (syncValidation) {
			features.pNext = createInfo.pNext;
			createInfo.pNext = &features;
		}
	}

	if (!Vulkan::check(vkCreateInstance(&createInfo, nullptr, &m_instance), "vkCreateInstance"))
		return false;
	volkLoadInstance(m_instance);

	if (m_validation) {
		Vulkan::check(vkCreateDebugUtilsMessengerEXT(m_instance, &messengerInfo, nullptr, &m_messenger), "vkCreateDebugUtilsMessengerEXT");
		CATALYST_CORE_INFO("Vulkan: validation katmanı açık{0}", syncValidation ? " (senkronizasyon doğrulamasıyla)" : "");
	}
	return true;
}

bool VKBackend::createSurface(Window& window) {
	void* handle = window.getNativeHandle();
	if (!handle) {
		CATALYST_CORE_ERROR("Vulkan: pencerenin işletim sistemi tanıtıcısı yok.");
		return false;
	}
	return VKSwapchain::createSurface(m_instance, handle, m_surface);
}

bool VKBackend::selectPhysicalDevice() {
	uint32_t count = 0;
	vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
	std::vector<VkPhysicalDevice> devices(count);
	vkEnumeratePhysicalDevices(m_instance, &count, devices.data());

	int64_t bestScore = -1;
	for (VkPhysicalDevice candidate : devices) {
		VkPhysicalDeviceProperties properties{};
		vkGetPhysicalDeviceProperties(candidate, &properties);
		const auto reject = [&](const char* reason) { CATALYST_CORE_TRACE("Vulkan: '{0}' uygun değil: {1}", properties.deviceName, reason); };
		if (properties.apiVersion < VK_API_VERSION_1_3) {
			reject("Vulkan 1.3 yok");
			continue;
		}

		uint32_t familyCount = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
		std::vector<VkQueueFamilyProperties> families(familyCount);
		vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
		std::optional<uint32_t> family;
		for (uint32_t i = 0; i < familyCount && !family; ++i) {
			VkBool32 present = VK_FALSE;
			vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, m_surface, &present);
			if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present)
				family = i;
		}
		if (!family) {
			reject("hem çizim hem present yapabilen kuyruk ailesi yok");
			continue;
		}

		uint32_t extensionCount = 0;
		vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, nullptr);
		std::vector<VkExtensionProperties> extensions(extensionCount);
		vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, extensions.data());
		if (!hasExtension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
			reject("VK_KHR_swapchain yok");
			continue;
		}

		VkPhysicalDeviceVulkan13Features features13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
		VkPhysicalDeviceFeatures2 features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		features.pNext = &features13;
		vkGetPhysicalDeviceFeatures2(candidate, &features);
		if (!features13.dynamicRendering || !features13.synchronization2) {
			reject("dynamic rendering / synchronization2 yok");
			continue;
		}

		VkPhysicalDeviceMemoryProperties memory{};
		vkGetPhysicalDeviceMemoryProperties(candidate, &memory);
		uint64_t deviceLocal = 0;
		for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
			if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
				deviceLocal += memory.memoryHeaps[i].size;

		// Ayrık GPU tercih edilir, eşitlikte belleği büyük olan.
		int64_t score = static_cast<int64_t>(deviceLocal >> 20);
		if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1'000'000;
		else if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 100'000;
		if (score > bestScore) {
			bestScore = score;
			m_physicalDevice = candidate;
			m_queueFamily = *family;
			m_properties = properties;
		}
	}

	if (!m_physicalDevice) {
		CATALYST_CORE_ERROR("Vulkan: uygun GPU bulunamadı (Vulkan 1.3, dynamic rendering, synchronization2 ve present gerekli).");
		return false;
	}
	m_limits = m_properties.limits;
	return true;
}

bool VKBackend::createLogicalDevice() {
	// Desteklenen özellikler -> açılacak özellikler (yalnızca gerekenler ve faydalı olanlar).
	VkPhysicalDeviceVulkan13Features supported13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	VkPhysicalDeviceVulkan12Features supported12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	VkPhysicalDeviceVulkan11Features supported11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
	VkPhysicalDeviceFeatures2 supported{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	supported.pNext = &supported13;
	supported13.pNext = &supported12;
	supported12.pNext = &supported11;
	vkGetPhysicalDeviceFeatures2(m_physicalDevice, &supported);

	VkPhysicalDeviceVulkan13Features enabled13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	enabled13.dynamicRendering = VK_TRUE;
	enabled13.synchronization2 = VK_TRUE;
	enabled13.shaderDemoteToHelperInvocation = supported13.shaderDemoteToHelperInvocation;	// HLSL clip/discard
	VkPhysicalDeviceVulkan12Features enabled12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	enabled12.scalarBlockLayout = supported12.scalarBlockLayout;	// -fvk-use-dx-layout (D3D cbuffer düzeni)
	VkPhysicalDeviceVulkan11Features enabled11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };
	enabled11.shaderDrawParameters = supported11.shaderDrawParameters;	// SV_InstanceID / SV_VertexID
	VkPhysicalDeviceFeatures2 enabled{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	enabled.features.fillModeNonSolid = supported.features.fillModeNonSolid;	// wireframe
	enabled.features.samplerAnisotropy = supported.features.samplerAnisotropy;
	enabled.pNext = &enabled13;
	enabled13.pNext = &enabled12;
	enabled12.pNext = &enabled11;
	m_fillModeNonSolid = enabled.features.fillModeNonSolid;
	m_samplerAnisotropy = enabled.features.samplerAnisotropy;
	m_scalarBlockLayout = enabled12.scalarBlockLayout;

	const float priority = 1.0f;
	VkDeviceQueueCreateInfo queueInfo{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	queueInfo.queueFamilyIndex = m_queueFamily;
	queueInfo.queueCount = 1;
	queueInfo.pQueuePriorities = &priority;

	const char* extensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	VkDeviceCreateInfo createInfo{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	createInfo.pNext = &enabled;
	createInfo.queueCreateInfoCount = 1;
	createInfo.pQueueCreateInfos = &queueInfo;
	createInfo.enabledExtensionCount = 1;
	createInfo.ppEnabledExtensionNames = extensions;
	if (!Vulkan::check(vkCreateDevice(m_physicalDevice, &createInfo, nullptr, &m_device), "vkCreateDevice"))
		return false;
	// Cihaz fonksiyonları doğrudan sürücüden (yükleyicinin dağıtıcısı atlanır).
	volkLoadDevice(m_device);
	vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);

	VkPhysicalDeviceVulkan12Properties properties12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
	VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	properties.pNext = &properties12;
	vkGetPhysicalDeviceProperties2(m_physicalDevice, &properties);

	m_info.apiName = "Vulkan";
	m_info.apiVersion = std::format("{} ({} {})", versionString(m_properties.apiVersion), properties12.driverName, properties12.driverInfo);
	m_info.deviceName = m_properties.deviceName;
	m_info.vendor = vendorName(m_properties.vendorID);
	m_info.validation = m_validation;
	return true;
}

bool VKBackend::createAllocator() {
	VmaAllocatorCreateInfo createInfo{};
	createInfo.physicalDevice = m_physicalDevice;
	createInfo.device = m_device;
	createInfo.instance = m_instance;
	createInfo.vulkanApiVersion = VK_API_VERSION_1_3;
	VmaVulkanFunctions functions{};
	if (!Vulkan::check(vmaImportVulkanFunctionsFromVolk(&createInfo, &functions), "vmaImportVulkanFunctionsFromVolk"))
		return false;
	createInfo.pVulkanFunctions = &functions;
	return Vulkan::check(vmaCreateAllocator(&createInfo, &m_allocator), "vmaCreateAllocator");
}

bool VKBackend::createFrameResources() {
	for (uint32_t i = 0; i < MaxFramesInFlight; ++i) {
		FrameResources& frame = m_frames[i];
		VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
		poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
		poolInfo.queueFamilyIndex = m_queueFamily;
		if (!Vulkan::check(vkCreateCommandPool(m_device, &poolInfo, nullptr, &frame.commandPool), "vkCreateCommandPool"))
			return false;
		VkCommandBuffer buffers[2] = {};
		VkCommandBufferAllocateInfo allocateInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		allocateInfo.commandPool = frame.commandPool;
		allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocateInfo.commandBufferCount = 2;
		if (!Vulkan::check(vkAllocateCommandBuffers(m_device, &allocateInfo, buffers), "vkAllocateCommandBuffers"))
			return false;
		frame.commandBuffer = buffers[0];
		frame.uploadCommandBuffer = buffers[1];

		VkFenceCreateInfo fenceInfo{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		VkSemaphoreCreateInfo semaphoreInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		if (!Vulkan::check(vkCreateFence(m_device, &fenceInfo, nullptr, &frame.fence), "vkCreateFence")
			|| !Vulkan::check(vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &frame.imageAvailable), "vkCreateSemaphore"))
			return false;

		setObjectName(VK_OBJECT_TYPE_COMMAND_BUFFER, reinterpret_cast<uint64_t>(frame.commandBuffer), std::format("Frame{}", i));
		setObjectName(VK_OBJECT_TYPE_COMMAND_BUFFER, reinterpret_cast<uint64_t>(frame.uploadCommandBuffer), std::format("Frame{}.Uploads", i));
	}
	return true;
}

void VKBackend::loadPipelineCache() {
	m_pipelineCachePath = FileSystem::resolve("project://Library/PipelineCache")
		/ std::format("vulkan-{:04x}-{:04x}.bin", m_properties.vendorID, m_properties.deviceID);

	// Başlık bu cihaza (sürücü sürümü dahil: pipelineCacheUUID) ait değilse önbellek boş başlar.
	std::vector<char> data;
	if (std::ifstream file(m_pipelineCachePath, std::ios::binary | std::ios::ate); file) {
		data.resize(static_cast<size_t>(file.tellg()));
		file.seekg(0);
		file.read(data.data(), static_cast<std::streamsize>(data.size()));
		VkPipelineCacheHeaderVersionOne header{};
		const bool valid = file && data.size() >= sizeof(header)
			&& (std::memcpy(&header, data.data(), sizeof(header)), true)
			&& header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE
			&& header.vendorID == m_properties.vendorID && header.deviceID == m_properties.deviceID
			&& std::memcmp(header.pipelineCacheUUID, m_properties.pipelineCacheUUID, VK_UUID_SIZE) == 0;
		if (!valid)
			data.clear();
	}

	VkPipelineCacheCreateInfo createInfo{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
	createInfo.initialDataSize = data.size();
	createInfo.pInitialData = data.empty() ? nullptr : data.data();
	if (vkCreatePipelineCache(m_device, &createInfo, nullptr, &m_pipelineCache) != VK_SUCCESS) {
		createInfo.initialDataSize = 0;
		createInfo.pInitialData = nullptr;
		Vulkan::check(vkCreatePipelineCache(m_device, &createInfo, nullptr, &m_pipelineCache), "vkCreatePipelineCache");
	}
	CATALYST_CORE_TRACE("Vulkan: pipeline önbelleği {0} ({1} bayt)", data.empty() ? "boş" : "diskten yüklendi", data.size());
}

void VKBackend::savePipelineCache() {
	if (!m_pipelineCache || m_pipelineCachePath.empty())
		return;
	size_t size = 0;
	if (vkGetPipelineCacheData(m_device, m_pipelineCache, &size, nullptr) != VK_SUCCESS || size == 0)
		return;
	std::vector<char> data(size);
	if (vkGetPipelineCacheData(m_device, m_pipelineCache, &size, data.data()) != VK_SUCCESS)
		return;
	std::error_code ec;
	std::filesystem::create_directories(m_pipelineCachePath.parent_path(), ec);
	std::ofstream file(m_pipelineCachePath, std::ios::binary | std::ios::trunc);
	file.write(data.data(), static_cast<std::streamsize>(size));
	CATALYST_CORE_TRACE("Vulkan: {0} pipeline oluşturuldu ({1:.1f} ms); pipeline önbelleği kaydedildi ({2} bayt)", m_pipelinesCreated,
		m_pipelineCreateMs, size);
}

bool VKBackend::createDefaultResources() {
	const std::byte black[4] = { std::byte{ 0 }, std::byte{ 0 }, std::byte{ 0 }, std::byte{ 255 } };
	auto texture = createTexture({ .width = 1, .height = 1, .format = Format::R8G8B8A8_UNorm, .usage = TextureUsage::Sampled, .debugName = "Vulkan.Fallback" }, black);
	m_fallbackTexture.reset(static_cast<VKTexture*>(texture.release()));

	std::vector<std::byte> zeros(FallbackUniformBufferSize);
	auto buffer = createBuffer({ .size = FallbackUniformBufferSize, .usage = BufferUsage::Uniform, .debugName = "Vulkan.FallbackUniforms" }, zeros);
	m_fallbackUniformBuffer.reset(static_cast<VKBuffer*>(buffer.release()));

	VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	samplerInfo.magFilter = VK_FILTER_LINEAR;
	samplerInfo.minFilter = VK_FILTER_LINEAR;
	samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
	samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
	const bool sampler = Vulkan::check(vkCreateSampler(m_device, &samplerInfo, nullptr, &m_fallbackSampler), "vkCreateSampler (fallback)");
	return m_fallbackTexture && m_fallbackUniformBuffer && sampler;
}

VKBackend::~VKBackend() {
	if (m_device) {
		vkDeviceWaitIdle(m_device);
		savePipelineCache();
		m_commandList.reset();
		m_swapchainDepth.reset();
		m_fallbackTexture.reset();
		m_fallbackUniformBuffer.reset();
		if (m_fallbackSampler)
			vkDestroySampler(m_device, m_fallbackSampler, nullptr);
		for (FrameResources& frame : m_frames) {
			for (StagingChunk& chunk : frame.staging)
				destroyStagingChunk(chunk);
			frame.staging.clear();
			frame.retiredTextures.clear();
			if (frame.commandPool) vkDestroyCommandPool(m_device, frame.commandPool, nullptr);
			if (frame.fence) vkDestroyFence(m_device, frame.fence, nullptr);
			if (frame.imageAvailable) vkDestroySemaphore(m_device, frame.imageAvailable, nullptr);
		}
		m_swapchain.destroy();
		for (VkDescriptorPool pool : m_descriptorPools)
			vkDestroyDescriptorPool(m_device, pool, nullptr);
		for (auto& [key, layout] : m_setLayouts)
			vkDestroyDescriptorSetLayout(m_device, layout->layout, nullptr);
		for (auto& [key, layout] : m_pipelineLayouts)
			vkDestroyPipelineLayout(m_device, layout, nullptr);
		if (m_pipelineCache)
			vkDestroyPipelineCache(m_device, m_pipelineCache, nullptr);
		if (m_allocator)
			vmaDestroyAllocator(m_allocator);
		vkDestroyDevice(m_device, nullptr);
	}
	if (m_surface)
		vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
	if (m_messenger)
		vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
	if (m_instance)
		vkDestroyInstance(m_instance, nullptr);
}

void VKBackend::setObjectName(VkObjectType type, uint64_t handle, const std::string& name) const {
	if (!m_debugUtils || name.empty() || handle == 0)
		return;
	VkDebugUtilsObjectNameInfoEXT info{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
	info.objectType = type;
	info.objectHandle = handle;
	info.pObjectName = name.c_str();
	vkSetDebugUtilsObjectNameEXT(m_device, &info);
}

// --- Yüklemeler ---

uint32_t VKBackend::uploadSlot() const {
	// Frame içinde bu frame'in yuvası; dışında bir sonraki frame'in (Device frame numarasını beginFrame'de artırır).
	return m_inFrame ? m_frameSlot : static_cast<uint32_t>((m_rhiDevice.getFrameNumber() + 1) % MaxFramesInFlight);
}

void VKBackend::prepareFrame(uint32_t slot) {
	FrameResources& frame = m_frames[slot];
	if (frame.prepared)
		return;
	Vulkan::check(vkWaitForFences(m_device, 1, &frame.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
	// Geçici yükleme alanı: ilk (varsayılan boyutlu) parça kalır, büyük yüklemeler için açılanlar bırakılır.
	for (size_t i = frame.staging.size(); i-- > 0;) {
		if (i > 0 || frame.staging[i].size != StagingChunkSize) {
			destroyStagingChunk(frame.staging[i]);
			frame.staging.erase(frame.staging.begin() + static_cast<std::ptrdiff_t>(i));
		}
	}
	if (!frame.staging.empty())
		frame.staging[0].used = 0;
	frame.retiredTextures.clear();
	vkResetCommandPool(m_device, frame.commandPool, 0);
	frame.prepared = true;
	frame.uploadsRecording = false;
}

VkCommandBuffer VKBackend::getUploadCommandBuffer() {
	const uint32_t slot = uploadSlot();
	prepareFrame(slot);
	FrameResources& frame = m_frames[slot];
	if (!frame.uploadsRecording) {
		VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkBeginCommandBuffer(frame.uploadCommandBuffer, &beginInfo);
		// Önceki frame'ler (hâlâ GPU'da olabilir) üzerine yazılacak kaynakları okuyor olabilir: önce onlar bitsin.
		Vulkan::BarrierBatch barriers;
		barriers.memory(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
			VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
		barriers.flush(frame.uploadCommandBuffer);
		frame.uploadsRecording = true;
		frame.uploadedBuffers.clear();
	}
	return frame.uploadCommandBuffer;
}

VKBackend::StagingAllocation VKBackend::allocateStaging(uint64_t size, uint64_t alignment) {
	FrameResources& frame = m_frames[uploadSlot()];
	if (!frame.staging.empty()) {
		StagingChunk& chunk = frame.staging.back();
		const uint64_t offset = alignUp(chunk.used, alignment);
		if (offset + size <= chunk.size) {
			chunk.used = offset + size;
			return { chunk.buffer, offset, chunk.mapped + offset };
		}
	}

	StagingChunk chunk;
	chunk.size = std::max(StagingChunkSize, alignUp(size, 256));
	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = chunk.size;
	bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	VmaAllocationCreateInfo allocationInfo{};
	allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
	allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
	VmaAllocationInfo info{};
	if (!Vulkan::check(vmaCreateBuffer(m_allocator, &bufferInfo, &allocationInfo, &chunk.buffer, &chunk.allocation, &info), "vmaCreateBuffer (staging)"))
		return {};
	chunk.mapped = static_cast<std::byte*>(info.pMappedData);
	chunk.used = size;
	setObjectName(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<uint64_t>(chunk.buffer), "Vulkan.Staging");
	frame.staging.push_back(chunk);
	return { chunk.buffer, 0, chunk.mapped };
}

void VKBackend::destroyStagingChunk(StagingChunk& chunk) {
	if (chunk.buffer)
		vmaDestroyBuffer(m_allocator, chunk.buffer, chunk.allocation);
	chunk = {};
}

void VKBackend::finishUploadCommands(FrameResources& frame) {
	// Yüklemelerin yazdıkları, ardından gelen bütün komutlar (aynı submit'teki ana tampon) için görünür olsun.
	Vulkan::BarrierBatch barriers;
	barriers.memory(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
	barriers.flush(frame.uploadCommandBuffer);
	vkEndCommandBuffer(frame.uploadCommandBuffer);
}

void VKBackend::flushPendingUploads() {
	FrameResources& frame = m_frames[uploadSlot()];
	if (!frame.uploadsRecording)
		return;
	finishUploadCommands(frame);
	VkCommandBufferSubmitInfo commandInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	commandInfo.commandBuffer = frame.uploadCommandBuffer;
	VkSubmitInfo2 submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &commandInfo;
	vkResetFences(m_device, 1, &frame.fence);
	Vulkan::check(vkQueueSubmit2(m_queue, 1, &submit, frame.fence), "vkQueueSubmit2 (yüklemeler)");
	frame.prepared = false;
	frame.uploadsRecording = false;
}

// --- Buffer ---

std::unique_ptr<NativeBuffer> VKBackend::createBuffer(const BufferDesc& desc, std::span<const std::byte> initialData) {
	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.size = desc.size;
	// Kopyalar (yüklemeler, copyBuffer, readback) her buffer'da mümkün.
	bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if (hasFlag(desc.usage, BufferUsage::Vertex))  bufferInfo.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	if (hasFlag(desc.usage, BufferUsage::Index))   bufferInfo.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	if (hasFlag(desc.usage, BufferUsage::Uniform)) bufferInfo.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	if (hasFlag(desc.usage, BufferUsage::Storage)) bufferInfo.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

	VmaAllocationCreateInfo allocationInfo{};
	switch (desc.memory) {
	case MemoryType::GPUOnly:
		allocationInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		break;
	case MemoryType::Upload:
		allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
		allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
		break;
	case MemoryType::Readback:
		allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
		allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
		break;
	}

	auto buffer = std::make_unique<VKBuffer>();
	buffer->allocator = m_allocator;
	buffer->size = desc.size;
	buffer->memory = desc.memory;
	VmaAllocationInfo info{};
	if (!Vulkan::check(vmaCreateBuffer(m_allocator, &bufferInfo, &allocationInfo, &buffer->buffer, &buffer->allocation, &info),
		std::format("vmaCreateBuffer ('{}', {} bayt)", desc.debugName, desc.size).c_str()))
		return nullptr;
	buffer->mapped = static_cast<std::byte*>(info.pMappedData);
	setObjectName(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<uint64_t>(buffer->buffer), desc.debugName);
	if (!desc.debugName.empty())
		vmaSetAllocationName(m_allocator, buffer->allocation, desc.debugName.c_str());

	if (!initialData.empty())
		updateBuffer(*buffer, 0, initialData);
	return buffer;
}

void VKBackend::updateBuffer(NativeBuffer& nativeBuffer, uint64_t offset, std::span<const std::byte> data) {
	auto& buffer = static_cast<VKBuffer&>(nativeBuffer);
	if (data.empty())
		return;
	if (buffer.mapped) {
		// Upload: doğrudan yazılır (frame yuvası başına ayrı buffer kullanmak çağıranın sorumluluğu, bkz. MemoryType).
		std::memcpy(buffer.mapped + offset, data.data(), data.size());
		vmaFlushAllocation(m_allocator, buffer.allocation, offset, data.size());
		return;
	}
	const VkCommandBuffer commandBuffer = getUploadCommandBuffer();
	const StagingAllocation staging = allocateStaging(data.size(), 16);
	if (!staging.cpu)
		return;
	std::memcpy(staging.cpu, data.data(), data.size());
	// Aynı buffer bu tamponda yine yazılıyor (ör. bir frame'de iki kez değişen materyal): önceki kopya bitsin.
	if (!m_frames[uploadSlot()].uploadedBuffers.insert(buffer.buffer).second) {
		Vulkan::BarrierBatch barriers;
		barriers.memory(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		barriers.flush(commandBuffer);
	}
	const VkBufferCopy region{ staging.offset, offset, data.size() };
	vkCmdCopyBuffer(commandBuffer, staging.buffer, buffer.buffer, 1, &region);
}

void VKBackend::readBuffer(const NativeBuffer& nativeBuffer, uint64_t offset, std::span<std::byte> destination) {
	const auto& buffer = static_cast<const VKBuffer&>(nativeBuffer);
	if (!buffer.mapped || destination.empty())
		return;
	vmaInvalidateAllocation(m_allocator, buffer.allocation, offset, destination.size());
	std::memcpy(destination.data(), buffer.mapped + offset, destination.size());
}

// --- Texture ---

std::unique_ptr<VKTexture> VKBackend::createImage(const TextureDesc& desc) {
	const VkFormat format = Vulkan::toVkFormat(desc.format);
	if (format == VK_FORMAT_UNDEFINED) {
		CATALYST_CORE_ERROR("Vulkan texture '{0}': desteklenmeyen format.", desc.debugName);
		return nullptr;
	}
	VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (hasFlag(desc.usage, TextureUsage::Sampled))                usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
	if (hasFlag(desc.usage, TextureUsage::ColorAttachment))        usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if (hasFlag(desc.usage, TextureUsage::DepthStencilAttachment)) usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;

	VkImageFormatProperties formatProperties{};
	if (vkGetPhysicalDeviceImageFormatProperties(m_physicalDevice, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &formatProperties) != VK_SUCCESS
		|| desc.width > formatProperties.maxExtent.width || desc.height > formatProperties.maxExtent.height) {
		CATALYST_CORE_ERROR("Vulkan texture '{0}': bu GPU {1}x{2} boyutunda, bu format ve kullanımla texture desteklemiyor.", desc.debugName, desc.width, desc.height);
		return nullptr;
	}

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.format = format;
	imageInfo.extent = { desc.width, desc.height, 1 };
	imageInfo.mipLevels = desc.mipLevels;
	imageInfo.arrayLayers = 1;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.usage = usage;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	VmaAllocationCreateInfo allocationInfo{};
	allocationInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

	auto texture = std::make_unique<VKTexture>();
	texture->device = m_device;
	texture->allocator = m_allocator;
	texture->format = format;
	texture->rhiFormat = desc.format;
	texture->aspect = Vulkan::aspectMask(desc.format);
	texture->width = desc.width;
	texture->height = desc.height;
	texture->mipLevels = desc.mipLevels;
	const bool depth = isDepthFormat(desc.format);
	texture->attachmentLayout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	texture->restingLayout = hasFlag(desc.usage, TextureUsage::Sampled) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : texture->attachmentLayout;
	if (!Vulkan::check(vmaCreateImage(m_allocator, &imageInfo, &allocationInfo, &texture->image, &texture->allocation, nullptr),
		std::format("vmaCreateImage ('{}', {}x{})", desc.debugName, desc.width, desc.height).c_str()))
		return nullptr;
	if (!desc.debugName.empty())
		vmaSetAllocationName(m_allocator, texture->allocation, desc.debugName.c_str());

	VkFormatProperties properties{};
	vkGetPhysicalDeviceFormatProperties(m_physicalDevice, format, &properties);
	const VkFormatFeatureFlags features = properties.optimalTilingFeatures;
	texture->canBlit = (features & VK_FORMAT_FEATURE_BLIT_SRC_BIT) && (features & VK_FORMAT_FEATURE_BLIT_DST_BIT);
	texture->mipFilter = (features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;

	// Örnekleme görünümü: bütün mip'ler; depth+stencil formatında yalnızca depth örneklenebilir.
	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = texture->image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = format;
	viewInfo.subresourceRange = { static_cast<VkImageAspectFlags>(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, desc.mipLevels, 0, 1 };
	if (!Vulkan::check(vkCreateImageView(m_device, &viewInfo, nullptr, &texture->view), "vkCreateImageView"))
		return nullptr;
	texture->attachmentView = texture->view;
	const bool attachment = hasFlag(desc.usage, TextureUsage::ColorAttachment) || hasFlag(desc.usage, TextureUsage::DepthStencilAttachment);
	if (attachment && (desc.mipLevels > 1 || texture->aspect != viewInfo.subresourceRange.aspectMask)) {
		viewInfo.subresourceRange = { texture->aspect, 0, 1, 0, 1 };
		if (!Vulkan::check(vkCreateImageView(m_device, &viewInfo, nullptr, &texture->attachmentView), "vkCreateImageView (attachment)"))
			return nullptr;
	}
	setObjectName(VK_OBJECT_TYPE_IMAGE, reinterpret_cast<uint64_t>(texture->image), desc.debugName);
	setObjectName(VK_OBJECT_TYPE_IMAGE_VIEW, reinterpret_cast<uint64_t>(texture->view), desc.debugName);
	return texture;
}

std::unique_ptr<NativeTexture> VKBackend::createTexture(const TextureDesc& desc, std::span<const std::byte> mip0Data) {
	std::unique_ptr<VKTexture> texture = createImage(desc);
	if (!texture)
		return nullptr;
	if (!mip0Data.empty()) {
		uploadTextureRegion(*texture, 0, { 0, 0, desc.width, desc.height }, mip0Data, true);
	}
	else {
		// Verisiz texture (render target) de dinlenme düzenine geçer: ilk kullanımı (örnekleme ya da attachment)
		// aynı kurala uysun.
		Vulkan::BarrierBatch barriers;
		barriers.image(texture->image, texture->aspect, VK_IMAGE_LAYOUT_UNDEFINED, texture->restingLayout, true);
		barriers.flush(getUploadCommandBuffer());
	}
	return texture;
}

void VKBackend::uploadTextureRegion(VKTexture& texture, uint32_t mipLevel, const TextureRegion& region, std::span<const std::byte> data,
	bool discardContents) {
	const VkCommandBuffer commandBuffer = getUploadCommandBuffer();
	const uint64_t texelSize = getFormatSize(texture.rhiFormat);
	// vkCmdCopyBufferToImage: kaynak offset'i hem piksel boyutunun hem 4'ün katı olmalı.
	const StagingAllocation staging = allocateStaging(data.size(), std::lcm<uint64_t>(texelSize, 4));
	if (!staging.cpu)
		return;
	std::memcpy(staging.cpu, data.data(), data.size());

	Vulkan::BarrierBatch barriers;
	barriers.image(texture.image, texture.aspect, texture.restingLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, discardContents);
	barriers.flush(commandBuffer);

	VkBufferImageCopy copy{};
	copy.bufferOffset = staging.offset;
	copy.imageSubresource = { static_cast<VkImageAspectFlags>((texture.aspect & VK_IMAGE_ASPECT_COLOR_BIT) ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT), mipLevel, 0, 1 };
	copy.imageOffset = { static_cast<int32_t>(region.x), static_cast<int32_t>(region.y), 0 };
	copy.imageExtent = { region.width, region.height, 1 };
	vkCmdCopyBufferToImage(commandBuffer, staging.buffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

	if (mipLevel == 0 && texture.mipLevels > 1 && texture.canBlit) {
		generateMips(commandBuffer, texture);
		return;
	}
	if (mipLevel == 0 && texture.mipLevels > 1)
		CATALYST_CORE_WARN("Vulkan: format {0} için mip üretimi (blit) desteklenmiyor; alt seviyeler tanımsız kalıyor.", static_cast<int>(texture.format));
	barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, texture.restingLayout);
	barriers.flush(commandBuffer);
}

void VKBackend::generateMips(VkCommandBuffer commandBuffer, VKTexture& texture) {
	// Bütün seviyeler TRANSFER_DST'de, mip 0 dolu. Her seviye bir öncekinden yarı boyuta küçültülerek üretilir.
	Vulkan::BarrierBatch barriers;
	int32_t width = static_cast<int32_t>(texture.width), height = static_cast<int32_t>(texture.height);
	for (uint32_t level = 1; level < texture.mipLevels; ++level) {
		barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, false, level - 1, 1);
		barriers.flush(commandBuffer);

		const int32_t nextWidth = std::max(width / 2, 1), nextHeight = std::max(height / 2, 1);
		VkImageBlit blit{};
		blit.srcSubresource = { texture.aspect, level - 1, 0, 1 };
		blit.srcOffsets[1] = { width, height, 1 };
		blit.dstSubresource = { texture.aspect, level, 0, 1 };
		blit.dstOffsets[1] = { nextWidth, nextHeight, 1 };
		vkCmdBlitImage(commandBuffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &blit, texture.mipFilter);

		barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, texture.restingLayout, false, level - 1, 1);
		width = nextWidth;
		height = nextHeight;
	}
	barriers.image(texture.image, texture.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, texture.restingLayout, false, texture.mipLevels - 1, 1);
	barriers.flush(commandBuffer);
}

void VKBackend::updateTexture(NativeTexture& texture, const TextureDesc&, uint32_t mipLevel, const TextureRegion& region,
	std::span<const std::byte> data) {
	uploadTextureRegion(static_cast<VKTexture&>(texture), mipLevel, region, data, false);
}

// --- Sampler ---

std::unique_ptr<NativeSampler> VKBackend::createSampler(const SamplerDesc& desc) {
	VkSamplerCreateInfo info{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	info.magFilter = toVk(desc.magFilter);
	info.minFilter = toVk(desc.minFilter);
	info.mipmapMode = desc.mipFilter == Filter::Nearest ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
	info.addressModeU = toVk(desc.addressU);
	info.addressModeV = toVk(desc.addressV);
	info.addressModeW = toVk(desc.addressW);
	info.mipLodBias = desc.mipLodBias;
	info.anisotropyEnable = (m_samplerAnisotropy && desc.maxAnisotropy > 1.0f) ? VK_TRUE : VK_FALSE;
	info.maxAnisotropy = std::min(desc.maxAnisotropy, m_limits.maxSamplerAnisotropy);
	info.minLod = desc.minLod;
	info.maxLod = desc.maxLod;
	info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;	// GL'in varsayılan kenar rengi (0, 0, 0, 0)

	auto sampler = std::make_unique<VKSampler>();
	sampler->device = m_device;
	if (!Vulkan::check(vkCreateSampler(m_device, &info, nullptr, &sampler->sampler), "vkCreateSampler"))
		return nullptr;
	setObjectName(VK_OBJECT_TYPE_SAMPLER, reinterpret_cast<uint64_t>(sampler->sampler), desc.debugName);
	return sampler;
}

// --- Shader ve pipeline ---

const VKSetLayout* VKBackend::getSetLayout(std::vector<VkDescriptorSetLayoutBinding> bindings) {
	std::sort(bindings.begin(), bindings.end(), [](const auto& a, const auto& b) { return a.binding < b.binding; });
	std::vector<uint64_t> key;
	key.reserve(bindings.size());
	for (const VkDescriptorSetLayoutBinding& binding : bindings)
		key.push_back((static_cast<uint64_t>(binding.binding) << 32) | static_cast<uint64_t>(binding.descriptorType));
	if (auto it = m_setLayouts.find(key); it != m_setLayouts.end())
		return it->second.get();

	auto layout = std::make_unique<VKSetLayout>();
	VkDescriptorSetLayoutCreateInfo createInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	createInfo.bindingCount = static_cast<uint32_t>(bindings.size());
	createInfo.pBindings = bindings.data();
	if (!Vulkan::check(vkCreateDescriptorSetLayout(m_device, &createInfo, nullptr, &layout->layout), "vkCreateDescriptorSetLayout"))
		return nullptr;
	layout->bindings = std::move(bindings);
	return m_setLayouts.emplace(std::move(key), std::move(layout)).first->second.get();
}

VkPipelineLayout VKBackend::getPipelineLayout(const std::array<const VKSetLayout*, MaxResourceSets>& setLayouts) {
	std::array<VkDescriptorSetLayout, MaxResourceSets> handles{};
	for (uint32_t i = 0; i < MaxResourceSets; ++i)
		handles[i] = setLayouts[i] ? setLayouts[i]->layout : VK_NULL_HANDLE;
	if (auto it = m_pipelineLayouts.find(handles); it != m_pipelineLayouts.end())
		return it->second;

	// Bütün pipeline'lar aynı push constant aralığını kullanır: değerler pipeline değişince de korunur (GL'deki gibi).
	const VkPushConstantRange pushConstants{ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, MaxPushConstantSize };
	VkPipelineLayoutCreateInfo createInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	createInfo.setLayoutCount = MaxResourceSets;
	createInfo.pSetLayouts = handles.data();
	createInfo.pushConstantRangeCount = 1;
	createInfo.pPushConstantRanges = &pushConstants;
	VkPipelineLayout layout = VK_NULL_HANDLE;
	if (!Vulkan::check(vkCreatePipelineLayout(m_device, &createInfo, nullptr, &layout), "vkCreatePipelineLayout"))
		return VK_NULL_HANDLE;
	m_pipelineLayouts.emplace(handles, layout);
	return layout;
}

std::unique_ptr<NativeShader> VKBackend::createShader(const ShaderDesc& desc, const CompiledShader& compiled) {
	const std::string name = desc.debugName.empty() ? desc.path : desc.debugName;
	auto shader = std::make_unique<VKShader>();
	shader->device = m_device;
	for (const CompiledShaderStage& stage : compiled.stages) {
		VkShaderModuleCreateInfo createInfo{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
		createInfo.codeSize = stage.spirv.size() * sizeof(uint32_t);
		createInfo.pCode = stage.spirv.data();
		VkShaderModule module = VK_NULL_HANDLE;
		if (!Vulkan::check(vkCreateShaderModule(m_device, &createInfo, nullptr, &module), std::format("vkCreateShaderModule ({})", name).c_str()))
			return nullptr;
		if (stage.stage == ShaderStage::Vertex) {
			shader->vertex = module;
			shader->vertexEntry = stage.entryPoint;
			setObjectName(VK_OBJECT_TYPE_SHADER_MODULE, reinterpret_cast<uint64_t>(module), name + " (VS)");
		}
		else if (stage.stage == ShaderStage::Fragment) {
			shader->fragment = module;
			shader->fragmentEntry = stage.entryPoint;
			setObjectName(VK_OBJECT_TYPE_SHADER_MODULE, reinterpret_cast<uint64_t>(module), name + " (PS)");
		}
		else {
			vkDestroyShaderModule(m_device, module, nullptr);
		}
	}
	if (!shader->vertex || !shader->fragment) {
		CATALYST_CORE_ERROR("Vulkan shader '{0}': vertex ve fragment aşaması gerekli.", name);
		return nullptr;
	}

	// Descriptor set layout'ları reflection'dan. Binding numarası SPIR-V'deki gibi kaydırılmıştır (SpirvBindingShift).
	// Aşama bayrakları her zaman vertex|fragment: aynı kaynak kümesini kullanan shader'lar layout'u paylaşsın.
	const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	std::array<std::vector<VkDescriptorSetLayoutBinding>, MaxResourceSets> bindings;
	for (const UniformBufferReflection& ubo : compiled.reflection.uniformBuffers)
		bindings[ubo.set].push_back({ SpirvBindingShift::UniformBuffer + ubo.binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, stages, nullptr });
	for (const ResourceReflection& texture : compiled.reflection.textures)
		bindings[texture.set].push_back({ SpirvBindingShift::Texture + texture.binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, stages, nullptr });
	for (const ResourceReflection& sampler : compiled.reflection.samplers)
		bindings[sampler.set].push_back({ SpirvBindingShift::Sampler + sampler.binding, VK_DESCRIPTOR_TYPE_SAMPLER, 1, stages, nullptr });
	for (uint32_t set = 0; set < MaxResourceSets; ++set) {
		if (!bindings[set].empty())
			shader->usedSets |= 1u << set;
		shader->setLayouts[set] = getSetLayout(std::move(bindings[set]));
		if (!shader->setLayouts[set])
			return nullptr;
	}
	shader->layout = getPipelineLayout(shader->setLayouts);
	if (!shader->layout)
		return nullptr;
	return shader;
}

std::unique_ptr<NativePipeline> VKBackend::createGraphicsPipeline(const GraphicsPipelineDesc& desc, const NativeShader& nativeShader) {
	CATALYST_PROFILE_FUNCTION();
	const auto& shader = static_cast<const VKShader&>(nativeShader);

	VkPipelineShaderStageCreateInfo stages[2]{};
	stages[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, shader.vertex, shader.vertexEntry.c_str(), nullptr };
	stages[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, shader.fragment, shader.fragmentEntry.c_str(), nullptr };

	// Vertex girdileri: slot başına bir binding; elemanlar sırayla 0, 1, ... konumlarına (matrisler sütun başına).
	std::vector<VkVertexInputBindingDescription> vertexBindings;
	std::vector<VkVertexInputAttributeDescription> attributes;
	uint32_t location = 0;
	for (uint32_t slot = 0; slot < desc.vertexLayouts.size(); ++slot) {
		const VertexLayout& layout = desc.vertexLayouts[slot];
		vertexBindings.push_back({ slot, layout.getStride(),
			layout.getInputRate() == VertexInputRate::PerInstance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX });
		for (const VertexElement& element : layout) {
			for (uint32_t column = 0; column < element.getLocationCount(); ++column)
				attributes.push_back({ location++, slot, Vulkan::toVkVertexFormat(element.type), element.offset + column * element.getComponentCount() * 4u });
		}
	}
	VkPipelineVertexInputStateCreateInfo vertexInput{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	vertexInput.vertexBindingDescriptionCount = static_cast<uint32_t>(vertexBindings.size());
	vertexInput.pVertexBindingDescriptions = vertexBindings.data();
	vertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
	vertexInput.pVertexAttributeDescriptions = attributes.data();

	VkPipelineInputAssemblyStateCreateInfo inputAssembly{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
	inputAssembly.topology = toVk(desc.topology);

	VkPipelineViewportStateCreateInfo viewport{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo rasterization{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
	rasterization.polygonMode = VK_POLYGON_MODE_FILL;
	if (desc.rasterizer.polygonMode == PolygonMode::Line) {
		if (m_fillModeNonSolid)
			rasterization.polygonMode = VK_POLYGON_MODE_LINE;
		else
			CATALYST_CORE_WARN("Vulkan pipeline '{0}': GPU wireframe (fillModeNonSolid) desteklemiyor; dolu çiziliyor.", desc.debugName);
	}
	rasterization.cullMode = toVk(desc.rasterizer.cullMode);
	// Viewport negatif yükseklikle çevrildiği için (setViewport) görüntüde görülen sarılma yönü GL'dekiyle aynı.
	rasterization.frontFace = desc.rasterizer.frontFace == FrontFace::CounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
	rasterization.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisample{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineDepthStencilStateCreateInfo depthStencil{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
	const bool hasDepth = desc.depthFormat != Format::Unknown;
	depthStencil.depthTestEnable = (hasDepth && desc.depthStencil.depthTest) ? VK_TRUE : VK_FALSE;
	depthStencil.depthWriteEnable = (hasDepth && desc.depthStencil.depthWrite) ? VK_TRUE : VK_FALSE;
	depthStencil.depthCompareOp = toVk(desc.depthStencil.depthCompare);

	std::vector<VkPipelineColorBlendAttachmentState> blendAttachments(desc.colorFormats.size());
	for (VkPipelineColorBlendAttachmentState& attachment : blendAttachments) {
		attachment.blendEnable = desc.blend.enabled ? VK_TRUE : VK_FALSE;
		attachment.srcColorBlendFactor = toVk(desc.blend.srcColor);
		attachment.dstColorBlendFactor = toVk(desc.blend.dstColor);
		attachment.colorBlendOp = toVk(desc.blend.colorOp);
		attachment.srcAlphaBlendFactor = toVk(desc.blend.srcAlpha);
		attachment.dstAlphaBlendFactor = toVk(desc.blend.dstAlpha);
		attachment.alphaBlendOp = toVk(desc.blend.alphaOp);
		attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	}
	VkPipelineColorBlendStateCreateInfo colorBlend{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
	colorBlend.attachmentCount = static_cast<uint32_t>(blendAttachments.size());
	colorBlend.pAttachments = blendAttachments.data();

	const VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamic{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = dynamicStates;

	// Dynamic rendering: pipeline yalnızca hedef formatlarını bilir (RenderPass nesnesi yok).
	std::vector<VkFormat> colorFormats;
	for (Format format : desc.colorFormats)
		colorFormats.push_back(Vulkan::toVkFormat(format));
	VkPipelineRenderingCreateInfo rendering{ VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
	rendering.colorAttachmentCount = static_cast<uint32_t>(colorFormats.size());
	rendering.pColorAttachmentFormats = colorFormats.data();
	if (hasDepth) {
		rendering.depthAttachmentFormat = Vulkan::toVkFormat(desc.depthFormat);
		if (hasStencil(desc.depthFormat))
			rendering.stencilAttachmentFormat = rendering.depthAttachmentFormat;
	}

	VkGraphicsPipelineCreateInfo createInfo{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	createInfo.pNext = &rendering;
	createInfo.stageCount = 2;
	createInfo.pStages = stages;
	createInfo.pVertexInputState = &vertexInput;
	createInfo.pInputAssemblyState = &inputAssembly;
	createInfo.pViewportState = &viewport;
	createInfo.pRasterizationState = &rasterization;
	createInfo.pMultisampleState = &multisample;
	createInfo.pDepthStencilState = &depthStencil;
	createInfo.pColorBlendState = &colorBlend;
	createInfo.pDynamicState = &dynamic;
	createInfo.layout = shader.layout;

	auto pipeline = std::make_unique<VKPipeline>();
	pipeline->device = m_device;
	const auto start = std::chrono::steady_clock::now();
	const VkResult result = vkCreateGraphicsPipelines(m_device, m_pipelineCache, 1, &createInfo, nullptr, &pipeline->pipeline);
	m_pipelineCreateMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	if (!Vulkan::check(result, std::format("vkCreateGraphicsPipelines ('{}')", desc.debugName).c_str()))
		return nullptr;
	++m_pipelinesCreated;
	pipeline->layout = shader.layout;
	pipeline->setLayouts = shader.setLayouts;
	pipeline->usedSets = shader.usedSets;
	pipeline->vertexBindingCount = static_cast<uint32_t>(vertexBindings.size());
	pipeline->topology = desc.topology;
	setObjectName(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<uint64_t>(pipeline->pipeline), desc.debugName);
	return pipeline;
}

// --- Resource set (descriptor set) ---

std::unique_ptr<NativeResourceSet> VKBackend::createResourceSet(const ResourceSetDesc& desc) {
	auto resourceSet = std::make_unique<VKResourceSet>();
	resourceSet->backend = this;
	resourceSet->desc = desc;
	return resourceSet;
}

bool VKBackend::allocateDescriptorSet(VkDescriptorSetLayout layout, VkDescriptorSet& set, VkDescriptorPool& pool) {
	VkDescriptorSetAllocateInfo allocateInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
	allocateInfo.descriptorSetCount = 1;
	allocateInfo.pSetLayouts = &layout;
	// Önce mevcut havuzlar (sondan başa: en yenisinde yer olma ihtimali yüksek), doluysa yeni havuz.
	for (auto it = m_descriptorPools.rbegin(); it != m_descriptorPools.rend(); ++it) {
		allocateInfo.descriptorPool = *it;
		if (vkAllocateDescriptorSets(m_device, &allocateInfo, &set) == VK_SUCCESS) {
			pool = *it;
			return true;
		}
	}

	const VkDescriptorPoolSize sizes[] = {
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, DescriptorPoolMaxSets * 2 },
		{ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, DescriptorPoolMaxSets * 4 },
		{ VK_DESCRIPTOR_TYPE_SAMPLER, DescriptorPoolMaxSets * 2 },
	};
	VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;	// ResourceSet silinince set'i geri verilir
	poolInfo.maxSets = DescriptorPoolMaxSets;
	poolInfo.poolSizeCount = 3;
	poolInfo.pPoolSizes = sizes;
	VkDescriptorPool newPool = VK_NULL_HANDLE;
	if (!Vulkan::check(vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &newPool), "vkCreateDescriptorPool"))
		return false;
	setObjectName(VK_OBJECT_TYPE_DESCRIPTOR_POOL, reinterpret_cast<uint64_t>(newPool), std::format("Vulkan.DescriptorPool{}", m_descriptorPools.size()));
	m_descriptorPools.push_back(newPool);
	allocateInfo.descriptorPool = newPool;
	if (!Vulkan::check(vkAllocateDescriptorSets(m_device, &allocateInfo, &set), "vkAllocateDescriptorSets"))
		return false;
	pool = newPool;
	return true;
}

void VKBackend::writeDescriptorSet(VkDescriptorSet set, const VKSetLayout& layout, const ResourceSetDesc* desc) {
	std::vector<VkWriteDescriptorSet> writes;
	std::vector<VkDescriptorBufferInfo> bufferInfos;
	std::vector<VkDescriptorImageInfo> imageInfos;
	writes.reserve(layout.bindings.size());
	bufferInfos.reserve(layout.bindings.size());
	imageInfos.reserve(layout.bindings.size());
	std::string missing;

	for (const VkDescriptorSetLayoutBinding& binding : layout.bindings) {
		VkWriteDescriptorSet write{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
		write.dstSet = set;
		write.dstBinding = binding.binding;
		write.descriptorCount = 1;
		write.descriptorType = binding.descriptorType;

		switch (binding.descriptorType) {
		case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER: {
			const uint32_t reg = binding.binding - SpirvBindingShift::UniformBuffer;
			VkDescriptorBufferInfo info{ m_fallbackUniformBuffer->buffer, 0, std::min<uint64_t>(FallbackUniformBufferSize, m_limits.maxUniformBufferRange) };
			bool found = false;
			if (desc) {
				for (const BufferBinding& bufferBinding : desc->buffers) {
					if (bufferBinding.binding != reg)
						continue;
					const Buffer* buffer = m_rhiDevice.getBuffer(bufferBinding.buffer);
					if (buffer && buffer->native) {
						const uint64_t available = buffer->desc.size - std::min(bufferBinding.offset, buffer->desc.size);
						uint64_t range = bufferBinding.size ? bufferBinding.size : available;
						range = std::min<uint64_t>(range, m_limits.maxUniformBufferRange);
						if (bufferBinding.offset % m_limits.minUniformBufferOffsetAlignment != 0)
							CATALYST_CORE_ERROR("ResourceSet '{0}': b{1} offset'i ({2}) {3}'ün katı olmalı.", desc->debugName, reg, bufferBinding.offset,
								m_limits.minUniformBufferOffsetAlignment);
						info = { static_cast<const VKBuffer&>(*buffer->native).buffer, bufferBinding.offset, range };
						found = true;
					}
					break;
				}
			}
			if (!found)
				missing += std::format(" b{}", reg);
			bufferInfos.push_back(info);
			write.pBufferInfo = &bufferInfos.back();
			break;
		}
		case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE: {
			const uint32_t reg = binding.binding - SpirvBindingShift::Texture;
			VkDescriptorImageInfo info{ VK_NULL_HANDLE, m_fallbackTexture->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			bool found = false;
			if (desc) {
				for (const TextureBinding& textureBinding : desc->textures) {
					if (textureBinding.binding != reg)
						continue;
					const Texture* texture = m_rhiDevice.getTexture(textureBinding.texture);
					if (texture && texture->native && hasFlag(texture->desc.usage, TextureUsage::Sampled)) {
						info.imageView = static_cast<const VKTexture&>(*texture->native).view;
						found = true;
					}
					break;
				}
			}
			if (!found)
				missing += std::format(" t{}", reg);
			imageInfos.push_back(info);
			write.pImageInfo = &imageInfos.back();
			break;
		}
		case VK_DESCRIPTOR_TYPE_SAMPLER: {
			const uint32_t reg = binding.binding - SpirvBindingShift::Sampler;
			VkDescriptorImageInfo info{ m_fallbackSampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
			bool found = false;
			if (desc) {
				for (const SamplerBinding& samplerBinding : desc->samplers) {
					if (samplerBinding.binding != reg)
						continue;
					const Sampler* sampler = m_rhiDevice.getSampler(samplerBinding.sampler);
					if (sampler && sampler->native) {
						info.sampler = static_cast<const VKSampler&>(*sampler->native).sampler;
						found = true;
					}
					break;
				}
			}
			if (!found)
				missing += std::format(" s{}", reg);
			imageInfos.push_back(info);
			write.pImageInfo = &imageInfos.back();
			break;
		}
		default:
			continue;
		}
		writes.push_back(write);
	}

	if (desc && !missing.empty())
		CATALYST_CORE_WARN("ResourceSet '{0}': shader'ın kullandığı{1} bağlı değil (ya da silinmiş); boş kaynak kullanılıyor.", desc->debugName, missing);
	if (!writes.empty())
		vkUpdateDescriptorSets(m_device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
}

VkDescriptorSet VKBackend::getDescriptorSet(const VKResourceSet& resourceSet, const VKSetLayout& layout) {
	for (const VKResourceSet::Entry& entry : resourceSet.sets)
		if (entry.layout == &layout)
			return entry.set;
	VKResourceSet::Entry entry;
	entry.layout = &layout;
	if (!allocateDescriptorSet(layout.layout, entry.set, entry.pool))
		return VK_NULL_HANDLE;
	writeDescriptorSet(entry.set, layout, &resourceSet.desc);
	setObjectName(VK_OBJECT_TYPE_DESCRIPTOR_SET, reinterpret_cast<uint64_t>(entry.set), resourceSet.desc.debugName);
	resourceSet.sets.push_back(entry);
	return entry.set;
}

VkDescriptorSet VKBackend::getFallbackDescriptorSet(const VKSetLayout& constLayout) {
	// Layout'lar backend'in önbelleğinde ve değiştirilebilir; dışarıya yalnızca const gösterilir.
	auto& layout = const_cast<VKSetLayout&>(constLayout);
	if (layout.fallbackSet)
		return layout.fallbackSet;
	CATALYST_CORE_WARN("Vulkan: shader'ın kullandığı bir set'e ResourceSet bağlanmamış; boş kaynaklar kullanılıyor.");
	if (!allocateDescriptorSet(layout.layout, layout.fallbackSet, layout.fallbackPool))
		return VK_NULL_HANDLE;
	writeDescriptorSet(layout.fallbackSet, layout, nullptr);
	return layout.fallbackSet;
}

void VKBackend::freeDescriptorSets(const VKResourceSet& resourceSet) {
	for (const VKResourceSet::Entry& entry : resourceSet.sets)
		vkFreeDescriptorSets(m_device, entry.pool, 1, &entry.set);
	resourceSet.sets.clear();
}

// --- Frame ---

bool VKBackend::recreateSwapchain() {
	CATALYST_PROFILE_FUNCTION();
	// Eski swapchain'in görüntüleri ve semaforları GPU'da kullanılmıyor olmalı.
	vkDeviceWaitIdle(m_device);
	m_swapchainDirty = false;
	if (!m_swapchain.create({ m_physicalDevice, m_device, m_surface, m_requestedWidth, m_requestedHeight, m_vsync })) {
		m_swapchainDepth.reset();
		m_swapchainDirty = true;	// küçültülmüş: geri açılınca yeniden denenir
		return false;
	}
	if (Vulkan::fromVkFormat(m_swapchain.getFormat()) != m_swapchainFormat)
		CATALYST_CORE_ERROR("Vulkan: swapchain formatı değişti; swapchain'e çizen pipeline'lar uyumsuz kalabilir.");

	const VkExtent2D extent = m_swapchain.getExtent();
	if (!m_swapchainDepth || m_swapchainDepth->width != extent.width || m_swapchainDepth->height != extent.height) {
		// Eskisinin geçişi henüz gönderilmemiş yükleme komutlarında olabilir: yuvanın fence'i beklenince silinir.
		if (m_swapchainDepth)
			m_frames[uploadSlot()].retiredTextures.push_back(std::move(m_swapchainDepth));
		auto depth = createTexture({ .width = extent.width, .height = extent.height, .format = getSwapchainDepthFormat(),
			.usage = TextureUsage::DepthStencilAttachment, .debugName = "Vulkan.SwapchainDepth" }, {});
		m_swapchainDepth.reset(static_cast<VKTexture*>(depth.release()));
	}
	return true;
}

CommandList& VKBackend::beginFrame(uint32_t frameSlot) {
	CATALYST_PROFILE_FUNCTION();
	m_frameSlot = frameSlot;
	m_inFrame = true;
	{
		CATALYST_PROFILE_SCOPE("VK::WaitFrameFence");
		prepareFrame(frameSlot);
	}
	FrameResources& frame = m_frames[frameSlot];

	// Swapchain görüntüsü. Alınamazsa (küçültülmüş pencere, yeniden oluşturulamadı) bu frame swapchain'e çizilmez.
	m_imageAcquired = false;
	m_swapchainImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	if (m_swapchainDirty)
		recreateSwapchain();
	if (m_swapchain.isValid()) {
		CATALYST_PROFILE_SCOPE("VK::AcquireImage");
		VkResult result = vkAcquireNextImageKHR(m_device, m_swapchain.get(), UINT64_MAX, frame.imageAvailable, VK_NULL_HANDLE, &m_imageIndex);
		if (result == VK_ERROR_OUT_OF_DATE_KHR && recreateSwapchain())
			result = vkAcquireNextImageKHR(m_device, m_swapchain.get(), UINT64_MAX, frame.imageAvailable, VK_NULL_HANDLE, &m_imageIndex);
		if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) {
			m_imageAcquired = true;
			if (result == VK_SUBOPTIMAL_KHR)
				m_swapchainDirty = true;
		}
		else if (result != VK_ERROR_OUT_OF_DATE_KHR) {
			Vulkan::check(result, "vkAcquireNextImageKHR");
		}
	}

	VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(frame.commandBuffer, &beginInfo);
	m_commandList->beginFrame(frame.commandBuffer);
	return *m_commandList;
}

void VKBackend::endFrame() {
	CATALYST_PROFILE_FUNCTION();
	FrameResources& frame = m_frames[m_frameSlot];
	m_commandList->endFrame();
	vkEndCommandBuffer(frame.commandBuffer);

	VkCommandBufferSubmitInfo commandInfos[2]{};
	uint32_t commandCount = 0;
	if (frame.uploadsRecording) {
		finishUploadCommands(frame);
		commandInfos[commandCount++] = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, frame.uploadCommandBuffer, 0 };
	}
	commandInfos[commandCount++] = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, frame.commandBuffer, 0 };

	VkSemaphoreSubmitInfo wait{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	wait.semaphore = frame.imageAvailable;
	wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkSemaphoreSubmitInfo signal{ VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSubmitInfo2 submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submit.commandBufferInfoCount = commandCount;
	submit.pCommandBufferInfos = commandInfos;
	if (m_imageAcquired) {
		signal.semaphore = m_swapchain.getRenderFinished(m_imageIndex);
		submit.waitSemaphoreInfoCount = 1;
		submit.pWaitSemaphoreInfos = &wait;
		submit.signalSemaphoreInfoCount = 1;
		submit.pSignalSemaphoreInfos = &signal;
	}
	vkResetFences(m_device, 1, &frame.fence);
	{
		CATALYST_PROFILE_SCOPE("VK::Submit");
		Vulkan::check(vkQueueSubmit2(m_queue, 1, &submit, frame.fence), "vkQueueSubmit2");
	}

	if (m_imageAcquired) {
		CATALYST_PROFILE_SCOPE("VK::Present");
		const VkSemaphore renderFinished = m_swapchain.getRenderFinished(m_imageIndex);
		const VkSwapchainKHR swapchain = m_swapchain.get();
		VkPresentInfoKHR present{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
		present.waitSemaphoreCount = 1;
		present.pWaitSemaphores = &renderFinished;
		present.swapchainCount = 1;
		present.pSwapchains = &swapchain;
		present.pImageIndices = &m_imageIndex;
		const VkResult result = vkQueuePresentKHR(m_queue, &present);
		if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
			m_swapchainDirty = true;
		else
			Vulkan::check(result, "vkQueuePresentKHR");
	}

	frame.prepared = false;
	frame.uploadsRecording = false;
	m_imageAcquired = false;
	m_inFrame = false;
}

void VKBackend::waitIdle() {
	if (!m_device)
		return;
	if (!m_inFrame)
		flushPendingUploads();
	vkDeviceWaitIdle(m_device);
}

void VKBackend::setVSync(bool enabled) {
	if (enabled == m_vsync)
		return;
	m_vsync = enabled;
	m_swapchainDirty = true;
}

void VKBackend::resizeSwapchain(uint32_t width, uint32_t height) {
	if (width == m_requestedWidth && height == m_requestedHeight)
		return;
	m_requestedWidth = width;
	m_requestedHeight = height;
	m_swapchainDirty = true;
}
