#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.hpp>
#include <GLFW/glfw3.h>

#include <nvrhi/vulkan.h>
#include <nvrhi/validation.h>

#include <verya/rhi/VulkanContext.h>
#include <verya/platform/Window.h>
#include <verya/core/Log.h>

#include <algorithm>
#include <cstring>
#include <vector>

#ifdef _WIN32
	#include <windows.h>
#else
	#include <dlfcn.h>
#endif

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace verya {

namespace {

class NvrhiMessageCallback final : public nvrhi::IMessageCallback
{
  public:
	uint32 errorCount = 0;

	void message(nvrhi::MessageSeverity severity, const char *messageText) override
	{
		switch (severity)
		{
			case nvrhi::MessageSeverity::Info:
				VERYA_LOG_INFO("NVRHI", messageText);
				break;
			case nvrhi::MessageSeverity::Warning:
				VERYA_LOG_WARN("NVRHI", messageText);
				break;
			case nvrhi::MessageSeverity::Error:
				++errorCount;
				VERYA_LOG_ERROR("NVRHI", messageText);
				break;
			case nvrhi::MessageSeverity::Fatal:
				++errorCount;
				VERYA_LOG_FATAL("NVRHI", messageText);
				break;
		}
	}
};

VKAPI_ATTR VkBool32 VKAPI_CALL vulkanDebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT *callbackData,
    void * /*userData*/)
{
	const char *msg = (callbackData && callbackData->pMessage) ? callbackData->pMessage : "";
	if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
		VERYA_LOG_ERROR("Vulkan", msg);
	else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
		VERYA_LOG_WARN("Vulkan", msg);
	else
		VERYA_LOG_DEBUG("Vulkan", msg);
	return VK_FALSE;
}

/// Process-lifetime handle to the Vulkan loader (vulkan-1.dll / libvulkan).
/// Unlike vk::DynamicLoader this never throws when the loader is missing: a missing
/// loader is reported as "not loaded" so callers can degrade gracefully instead of
/// terminating the process with an uncaught std::runtime_error.
class VulkanLoaderLibrary
{
  public:
	VulkanLoaderLibrary()
	{
#ifdef _WIN32
		m_handle = static_cast<void *>(LoadLibraryA("vulkan-1.dll"));
#elif defined(__APPLE__)
		m_handle = dlopen("libvulkan.1.dylib", RTLD_NOW | RTLD_LOCAL);
#else
		m_handle = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
		if (!m_handle)
			m_handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
#endif
	}

	// Deliberately never unloaded: function pointers handed to the vulkan.hpp dispatcher
	// and to GLFW must stay valid for the lifetime of the process.
	VulkanLoaderLibrary(const VulkanLoaderLibrary &) = delete;
	VulkanLoaderLibrary &operator=(const VulkanLoaderLibrary &) = delete;

	bool loaded() const { return m_handle != nullptr; }

	PFN_vkGetInstanceProcAddr getInstanceProcAddr() const
	{
		if (!m_handle)
			return nullptr;
#ifdef _WIN32
		return reinterpret_cast<PFN_vkGetInstanceProcAddr>(
		    GetProcAddress(static_cast<HMODULE>(m_handle), "vkGetInstanceProcAddr"));
#else
		return reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(m_handle, "vkGetInstanceProcAddr"));
#endif
	}

  private:
	void *m_handle = nullptr;
};

VulkanLoaderLibrary &vulkanLoader()
{
	static VulkanLoaderLibrary library;
	return library;
}

}

struct VulkanContext::Impl
{
	VulkanContextDesc desc;
	NvrhiMessageCallback nvrhiCallback;

	VkInstance instance = VK_NULL_HANDLE;
	VkDebugUtilsMessengerEXT debugMessenger = VK_NULL_HANDLE;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
	VkDevice device = VK_NULL_HANDLE;
	VkQueue graphicsQueue = VK_NULL_HANDLE;
	int32 graphicsQueueFamily = -1;
	std::string gpuNameStr;

	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	VkFormat vkSwapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
	nvrhi::Format nvrhiSwapchainFormat = nvrhi::Format::BGRA8_UNORM;
	uint32 swapWidth = 0;
	uint32 swapHeight = 0;
	std::vector<VkImage> swapchainImages;
	std::vector<nvrhi::TextureHandle> swapchainTextures;
	std::vector<nvrhi::FramebufferHandle> swapchainFramebuffers;

	static constexpr uint32 MAX_FRAMES_IN_FLIGHT = 2;
	std::vector<VkSemaphore> acquireSemaphores;
	std::vector<VkSemaphore> presentSemaphores;
	uint32 frameIndex = 0;
	uint32 currentImageIndex = 0;

	nvrhi::vulkan::DeviceHandle rawVkDevice;
	nvrhi::DeviceHandle nvrhiDevice;
	nvrhi::CommandListHandle commandLists[MAX_FRAMES_IN_FLIGHT];
	nvrhi::EventQueryHandle frameQueries[MAX_FRAMES_IN_FLIGHT];
	bool frameQueryPending[MAX_FRAMES_IN_FLIGHT] = { false, false };

	bool valid = false;
	bool swapchainDirty = false;

	bool createInstance()
	{
		if (!vulkanLoader().loaded())
		{
			VERYA_LOG_WARN("RHI", "Failed to load vulkan-1.dll; Vulkan unavailable");
			return false;
		}

		auto vkGetInstanceProcAddr = vulkanLoader().getInstanceProcAddr();
		if (!vkGetInstanceProcAddr)
		{
			VERYA_LOG_ERROR("RHI", "vkGetInstanceProcAddr not found in vulkan-1.dll");
			return false;
		}
		VULKAN_HPP_DEFAULT_DISPATCHER.init(vkGetInstanceProcAddr);
		if (!desc.headless)
			glfwInitVulkanLoader(vkGetInstanceProcAddr);

		std::vector<const char *> extensions;
		if (!desc.headless && desc.window && desc.window->nativeHandle())
		{
			uint32 glfwExtCount = 0;
			const char **glfwExts = glfwGetRequiredInstanceExtensions(&glfwExtCount);
			if (!glfwExts || glfwExtCount == 0)
			{
				VERYA_LOG_ERROR("RHI", "GLFW failed to provide required Vulkan instance extensions");
				return false;
			}
			for (uint32 i = 0; i < glfwExtCount; ++i)
				extensions.push_back(glfwExts[i]);
		}

		// Check if validation layer & debug utils are available
		std::vector<const char *> layers;
		bool hasDebugUtils = false;
		if (desc.enableValidation)
		{
			uint32 layerCount = 0;
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
			std::vector<VkLayerProperties> availableLayers(layerCount);
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data());
			for (const auto &lp : availableLayers)
			{
				if (std::strcmp(lp.layerName, "VK_LAYER_KHRONOS_validation") == 0)
				{
					layers.push_back("VK_LAYER_KHRONOS_validation");
					break;
				}
			}

			uint32 extCount = 0;
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
			std::vector<VkExtensionProperties> availableExts(extCount);
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceExtensionProperties(nullptr, &extCount, availableExts.data());
			for (const auto &ep : availableExts)
			{
				if (std::strcmp(ep.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
				{
					hasDebugUtils = true;
					extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
					break;
				}
			}
		}

		VkApplicationInfo appInfo{};
		appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		appInfo.pApplicationName = desc.appName.c_str();
		appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
		appInfo.pEngineName = "Verya2D";
		appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
		appInfo.apiVersion = VK_API_VERSION_1_2;

		VkInstanceCreateInfo createInfo{};
		createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		createInfo.pApplicationInfo = &appInfo;
		createInfo.enabledExtensionCount = static_cast<uint32>(extensions.size());
		createInfo.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();
		createInfo.enabledLayerCount = static_cast<uint32>(layers.size());
		createInfo.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();

		const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateInstance(&createInfo, nullptr, &instance);
		if (res != VK_SUCCESS)
		{
			VERYA_LOG_ERROR("RHI", "vkCreateInstance failed with VkResult ", static_cast<int>(res));
			return false;
		}

		VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Instance(instance));

		if (hasDebugUtils)
		{
			auto createDebugFn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
			    VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
			if (createDebugFn)
			{
				VkDebugUtilsMessengerCreateInfoEXT dbgInfo{};
				dbgInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
				dbgInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
				    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
				dbgInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
				    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
				    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
				dbgInfo.pfnUserCallback = vulkanDebugCallback;
				createDebugFn(instance, &dbgInfo, nullptr, &debugMessenger);
			}
		}

		return true;
	}

	bool createSurface()
	{
		if (desc.headless)
			return true;

		if (!desc.window || !desc.window->nativeHandle())
		{
			VERYA_LOG_ERROR("RHI", "Windowed VulkanContext requires a valid Window");
			return false;
		}

		const VkResult res = glfwCreateWindowSurface(instance, desc.window->nativeHandle(), nullptr, &surface);
		if (res != VK_SUCCESS)
		{
			VERYA_LOG_ERROR("RHI", "glfwCreateWindowSurface failed with VkResult ", static_cast<int>(res));
			return false;
		}
		return true;
	}

	bool pickPhysicalDeviceAndCreateDevice()
	{
		uint32 deviceCount = 0;
		VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
		if (deviceCount == 0)
		{
			VERYA_LOG_ERROR("RHI", "No Vulkan-capable physical devices found");
			return false;
		}

		std::vector<VkPhysicalDevice> devices(deviceCount);
		VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());

		int bestScore = -1;
		for (VkPhysicalDevice candidate : devices)
		{
			VkPhysicalDeviceProperties props{};
			VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceProperties(candidate, &props);

			// Require Vulkan 1.2 for timeline semaphores
			if (props.apiVersion < VK_API_VERSION_1_2)
				continue;

			uint32 qfCount = 0;
			VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qfCount, nullptr);
			std::vector<VkQueueFamilyProperties> qfProps(qfCount);
			VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &qfCount, qfProps.data());

			int32 foundFamily = -1;
			for (uint32 i = 0; i < qfCount; ++i)
			{
				const bool hasGraphics = (qfProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
				if (!hasGraphics)
					continue;

				if (!desc.headless)
				{
					VkBool32 presentSupport = VK_FALSE;
					VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &presentSupport);
					if (!presentSupport)
						continue;
				}

				foundFamily = static_cast<int32>(i);
				break;
			}

			if (foundFamily < 0)
				continue;

			int score = 10;
			if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
				score += 1000;
			else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
				score += 100;

			if (score > bestScore)
			{
				bestScore = score;
				physicalDevice = candidate;
				graphicsQueueFamily = foundFamily;
				gpuNameStr = props.deviceName;
			}
		}

		if (physicalDevice == VK_NULL_HANDLE)
		{
			VERYA_LOG_ERROR("RHI", "Failed to find a suitable Vulkan 1.2 GPU with Graphics queue");
			return false;
		}

		const float queuePriority = 1.0f;
		VkDeviceQueueCreateInfo queueCreateInfo{};
		queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queueCreateInfo.queueFamilyIndex = static_cast<uint32>(graphicsQueueFamily);
		queueCreateInfo.queueCount = 1;
		queueCreateInfo.pQueuePriorities = &queuePriority;

		VkPhysicalDeviceVulkan12Features vk12Features{};
		vk12Features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
		vk12Features.timelineSemaphore = VK_TRUE;

		VkPhysicalDeviceFeatures deviceFeatures{};
		std::vector<const char *> deviceExtensions;
		if (!desc.headless)
			deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

		// NVRHI's Vulkan backend always renders through dynamic rendering (vkCmdBeginRendering) and
		// synchronizes through synchronization2 (vkCmdPipelineBarrier2), so both are hard requirements.
		// Per the spec, vkGetDeviceProcAddr may return null for entry points of extensions that were
		// not enabled: strict drivers (Mesa/lavapipe) then crash, others (NVIDIA) work only by luck.
		// So require both here, and enable them explicitly on every device.
		static constexpr const char *requiredExtensions[] = {
			VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME,
			VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
		};
		{
			uint32 supportedCount = 0;
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &supportedCount, nullptr);
			std::vector<VkExtensionProperties> supportedExtensions(supportedCount);
			VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &supportedCount, supportedExtensions.data());
			for (const char *required : requiredExtensions)
			{
				const bool supported = std::any_of(supportedExtensions.begin(),
				                                   supportedExtensions.end(),
				                                   [&](const VkExtensionProperties &extension) {
					                                   return std::strcmp(extension.extensionName, required) == 0;
				                                   });
				if (!supported)
				{
					VERYA_LOG_ERROR("RHI", "GPU '", gpuNameStr, "' does not support ", required, ", which the renderer requires");
					return false;
				}
				deviceExtensions.push_back(required);
			}
		}

		VkDeviceCreateInfo devCreateInfo{};
		devCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		devCreateInfo.pNext = &vk12Features;
		devCreateInfo.queueCreateInfoCount = 1;
		devCreateInfo.pQueueCreateInfos = &queueCreateInfo;
		devCreateInfo.pEnabledFeatures = &deviceFeatures;
		devCreateInfo.enabledExtensionCount = static_cast<uint32>(deviceExtensions.size());
		devCreateInfo.ppEnabledExtensionNames = deviceExtensions.empty() ? nullptr : deviceExtensions.data();

		const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateDevice(physicalDevice, &devCreateInfo, nullptr, &device);
		if (res != VK_SUCCESS)
		{
			VERYA_LOG_ERROR("RHI", "vkCreateDevice failed with VkResult ", static_cast<int>(res));
			return false;
		}

		VULKAN_HPP_DEFAULT_DISPATCHER.init(vk::Device(device));
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceQueue(device, static_cast<uint32>(graphicsQueueFamily), 0, &graphicsQueue);

		nvrhi::vulkan::DeviceDesc nvrhiDesc;
		nvrhiDesc.errorCB = &nvrhiCallback;
		nvrhiDesc.instance = instance;
		nvrhiDesc.physicalDevice = physicalDevice;
		nvrhiDesc.device = device;
		nvrhiDesc.graphicsQueue = graphicsQueue;
		nvrhiDesc.graphicsQueueIndex = graphicsQueueFamily;
		nvrhiDesc.deviceExtensions = deviceExtensions.empty() ? nullptr : deviceExtensions.data();
		nvrhiDesc.numDeviceExtensions = deviceExtensions.size();

		rawVkDevice = nvrhi::vulkan::createDevice(nvrhiDesc);
		if (!rawVkDevice)
		{
			VERYA_LOG_ERROR("RHI", "nvrhi::vulkan::createDevice failed");
			return false;
		}

		if (desc.enableValidation)
			nvrhiDevice = nvrhi::validation::createValidationLayer(rawVkDevice);
		else
			nvrhiDevice = rawVkDevice;

		for (uint32 i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			commandLists[i] = nvrhiDevice->createCommandList();
			frameQueries[i] = nvrhiDevice->createEventQuery();
			frameQueryPending[i] = false;
		}
		VERYA_LOG_INFO("RHI", "Initialized NVRHI Vulkan on GPU: ", gpuNameStr, (desc.headless ? " (Headless)" : ""));
		return true;
	}

	bool createSyncObjects()
	{
		if (desc.headless)
			return true;

		acquireSemaphores.resize(MAX_FRAMES_IN_FLIGHT, VK_NULL_HANDLE);
		presentSemaphores.resize(MAX_FRAMES_IN_FLIGHT, VK_NULL_HANDLE);

		VkSemaphoreCreateInfo semInfo{};
		semInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

		for (uint32 i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i)
		{
			if (VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateSemaphore(device, &semInfo, nullptr, &acquireSemaphores[i]) != VK_SUCCESS ||
			    VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateSemaphore(device, &semInfo, nullptr, &presentSemaphores[i]) != VK_SUCCESS)
			{
				VERYA_LOG_ERROR("RHI", "Failed to create swapchain semaphores");
				return false;
			}
		}
		return true;
	}

	void destroySwapchain()
	{
		swapchainFramebuffers.clear();
		swapchainTextures.clear();
		swapchainImages.clear();
		if (swapchain != VK_NULL_HANDLE)
		{
			VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroySwapchainKHR(device, swapchain, nullptr);
			swapchain = VK_NULL_HANDLE;
		}
	}

	bool createSwapchain(int32 width, int32 height)
	{
		if (desc.headless)
			return true;

		if (width <= 0 || height <= 0)
			return false;

		VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle(device);
		destroySwapchain();

		VkSurfaceCapabilitiesKHR caps{};
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps);

		uint32 fmtCount = 0;
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &fmtCount, nullptr);
		std::vector<VkSurfaceFormatKHR> formats(fmtCount);
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &fmtCount, formats.data());

		VkSurfaceFormatKHR chosenFmt = formats[0];
		for (const auto &f : formats)
		{
			if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
			{
				chosenFmt = f;
				break;
			}
		}

		vkSwapchainFormat = chosenFmt.format;
		nvrhiSwapchainFormat = (chosenFmt.format == VK_FORMAT_R8G8B8A8_UNORM)
		    ? nvrhi::Format::RGBA8_UNORM
		    : nvrhi::Format::BGRA8_UNORM;

		VkExtent2D extent{};
		if (caps.currentExtent.width != UINT32_MAX)
		{
			extent = caps.currentExtent;
		}
		else
		{
			extent.width = std::clamp(static_cast<uint32>(width), caps.minImageExtent.width, caps.maxImageExtent.width);
			extent.height = std::clamp(static_cast<uint32>(height), caps.minImageExtent.height, caps.maxImageExtent.height);
		}
		swapWidth = extent.width;
		swapHeight = extent.height;

		uint32 imageCount = caps.minImageCount + 1;
		if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount)
			imageCount = caps.maxImageCount;

		VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
		if (!desc.vsync)
		{
			uint32 pmCount = 0;
			VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &pmCount, nullptr);
			std::vector<VkPresentModeKHR> modes(pmCount);
			VULKAN_HPP_DEFAULT_DISPATCHER.vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &pmCount, modes.data());
			bool hasMailbox = false;
			bool hasImmediate = false;
			for (VkPresentModeKHR m : modes)
			{
				if (m == VK_PRESENT_MODE_MAILBOX_KHR)
					hasMailbox = true;
				else if (m == VK_PRESENT_MODE_IMMEDIATE_KHR)
					hasImmediate = true;
			}
			if (hasMailbox)
				presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
			else if (hasImmediate)
				presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
		}

		VkSwapchainCreateInfoKHR scInfo{};
		scInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
		scInfo.surface = surface;
		scInfo.minImageCount = imageCount;
		scInfo.imageFormat = chosenFmt.format;
		scInfo.imageColorSpace = chosenFmt.colorSpace;
		scInfo.imageExtent = extent;
		scInfo.imageArrayLayers = 1;
		scInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		scInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		scInfo.preTransform = caps.currentTransform;
		scInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		scInfo.presentMode = presentMode;
		scInfo.clipped = VK_TRUE;

		const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateSwapchainKHR(device, &scInfo, nullptr, &swapchain);
		if (res != VK_SUCCESS)
		{
			VERYA_LOG_ERROR("RHI", "vkCreateSwapchainKHR failed with VkResult ", static_cast<int>(res));
			return false;
		}

		uint32 actualCount = 0;
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetSwapchainImagesKHR(device, swapchain, &actualCount, nullptr);
		swapchainImages.resize(actualCount);
		VULKAN_HPP_DEFAULT_DISPATCHER.vkGetSwapchainImagesKHR(device, swapchain, &actualCount, swapchainImages.data());

		swapchainTextures.reserve(actualCount);
		swapchainFramebuffers.reserve(actualCount);

		for (uint32 i = 0; i < actualCount; ++i)
		{
			nvrhi::TextureDesc texDesc;
			texDesc.width = swapWidth;
			texDesc.height = swapHeight;
			texDesc.format = nvrhiSwapchainFormat;
			texDesc.isRenderTarget = true;
			texDesc.initialState = nvrhi::ResourceStates::Present;
			texDesc.keepInitialState = true;
			texDesc.debugName = "SwapchainImage_" + std::to_string(i);

			nvrhi::TextureHandle tex = nvrhiDevice->createHandleForNativeTexture(
			    nvrhi::ObjectTypes::VK_Image,
			    nvrhi::Object(swapchainImages[i]),
			    texDesc);
			swapchainTextures.push_back(tex);

			// Pure 2D: color attachment ONLY, zero depth buffer
			nvrhi::FramebufferDesc fbDesc;
			fbDesc.addColorAttachment(tex);
			swapchainFramebuffers.push_back(nvrhiDevice->createFramebuffer(fbDesc));
		}

		swapWidth = extent.width;
		swapHeight = extent.height;
		swapchainDirty = false;
		return true;
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

VulkanContext::VulkanContext()
    : impl_(std::make_unique<Impl>())
{
}

VulkanContext::~VulkanContext()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool VulkanContext::initialize(const VulkanContextDesc &desc)
{
	if (impl_->valid)
		return true;

	impl_->desc = desc;
	if (!impl_->createInstance())
		return false;
	if (!impl_->createSurface())
	{
		shutdown();
		return false;
	}
	if (!impl_->pickPhysicalDeviceAndCreateDevice())
	{
		shutdown();
		return false;
	}
	if (!impl_->createSyncObjects())
	{
		shutdown();
		return false;
	}
	if (!desc.headless)
	{
		const int32 w = desc.window->framebufferWidth();
		const int32 h = desc.window->framebufferHeight();
		if (!impl_->createSwapchain(w, h))
		{
			shutdown();
			return false;
		}
	}

	impl_->valid = true;
	return true;
}

void VulkanContext::shutdown()
{
	if (!impl_)
		return;

	if (impl_->device != VK_NULL_HANDLE)
		VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle(impl_->device);

	for (uint32 i = 0; i < Impl::MAX_FRAMES_IN_FLIGHT; ++i)
	{
		impl_->commandLists[i] = nullptr;
		impl_->frameQueries[i] = nullptr;
		impl_->frameQueryPending[i] = false;
	}
	impl_->destroySwapchain();

	impl_->nvrhiDevice = nullptr;
	impl_->rawVkDevice = nullptr;

	for (VkSemaphore sem : impl_->acquireSemaphores)
	{
		if (sem != VK_NULL_HANDLE)
			VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroySemaphore(impl_->device, sem, nullptr);
	}
	impl_->acquireSemaphores.clear();

	for (VkSemaphore sem : impl_->presentSemaphores)
	{
		if (sem != VK_NULL_HANDLE)
			VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroySemaphore(impl_->device, sem, nullptr);
	}
	impl_->presentSemaphores.clear();

	if (impl_->device != VK_NULL_HANDLE)
	{
		VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroyDevice(impl_->device, nullptr);
		impl_->device = VK_NULL_HANDLE;
	}
	if (impl_->surface != VK_NULL_HANDLE)
	{
		VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroySurfaceKHR(impl_->instance, impl_->surface, nullptr);
		impl_->surface = VK_NULL_HANDLE;
	}
	if (impl_->debugMessenger != VK_NULL_HANDLE && impl_->instance != VK_NULL_HANDLE)
	{
		auto destroyDebugFn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
		    VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(impl_->instance, "vkDestroyDebugUtilsMessengerEXT"));
		if (destroyDebugFn)
			destroyDebugFn(impl_->instance, impl_->debugMessenger, nullptr);
		impl_->debugMessenger = VK_NULL_HANDLE;
	}
	if (impl_->instance != VK_NULL_HANDLE)
	{
		VULKAN_HPP_DEFAULT_DISPATCHER.vkDestroyInstance(impl_->instance, nullptr);
		impl_->instance = VK_NULL_HANDLE;
	}

	impl_->valid = false;
}

bool VulkanContext::resizeSwapchain(int32 width, int32 height)
{
	if (!impl_->valid || impl_->desc.headless || width <= 0 || height <= 0)
		return false;
	if (static_cast<uint32>(width) == impl_->swapWidth && static_cast<uint32>(height) == impl_->swapHeight && !impl_->swapchainDirty)
		return true;
	return impl_->createSwapchain(width, height);
}

bool VulkanContext::beginFrame()
{
	if (!impl_->valid)
		return false;
	if (impl_->desc.headless)
		return true;

	if (impl_->swapchainDirty && impl_->desc.window)
	{
		const int32 w = impl_->desc.window->framebufferWidth();
		const int32 h = impl_->desc.window->framebufferHeight();
		if (w <= 0 || h <= 0)
			return false;
		if (!impl_->createSwapchain(w, h))
			return false;
	}

	if (impl_->frameQueryPending[impl_->frameIndex] && impl_->frameQueries[impl_->frameIndex])
	{
		impl_->nvrhiDevice->waitEventQuery(impl_->frameQueries[impl_->frameIndex]);
		impl_->nvrhiDevice->resetEventQuery(impl_->frameQueries[impl_->frameIndex]);
		impl_->frameQueryPending[impl_->frameIndex] = false;
	}

	VkSemaphore acqSem = impl_->acquireSemaphores[impl_->frameIndex];
	const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkAcquireNextImageKHR(impl_->device, impl_->swapchain, UINT64_MAX, acqSem, VK_NULL_HANDLE, &impl_->currentImageIndex);
	if (res == VK_ERROR_OUT_OF_DATE_KHR)
	{
		impl_->swapchainDirty = true;
		if (impl_->desc.window)
			impl_->createSwapchain(impl_->desc.window->framebufferWidth(), impl_->desc.window->framebufferHeight());
		return false;
	}
	if (res == VK_SUBOPTIMAL_KHR)
		impl_->swapchainDirty = true;
	else if (res != VK_SUCCESS)
		return false;

	VkSemaphore presSem = impl_->presentSemaphores[impl_->frameIndex];
	impl_->rawVkDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, acqSem, 0);
	impl_->rawVkDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, presSem, 0);
	return true;
}

bool VulkanContext::endFrame()
{
	if (!impl_->valid)
		return false;
	if (impl_->desc.headless)
	{
		impl_->nvrhiDevice->runGarbageCollection();
		return true;
	}

	if (impl_->frameQueries[impl_->frameIndex])
	{
		impl_->nvrhiDevice->setEventQuery(impl_->frameQueries[impl_->frameIndex], nvrhi::CommandQueue::Graphics);
		impl_->frameQueryPending[impl_->frameIndex] = true;
	}

	VkSemaphore presSem = impl_->presentSemaphores[impl_->frameIndex];
	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.waitSemaphoreCount = 1;
	presentInfo.pWaitSemaphores = &presSem;
	presentInfo.swapchainCount = 1;
	presentInfo.pSwapchains = &impl_->swapchain;
	presentInfo.pImageIndices = &impl_->currentImageIndex;

	const VkResult res = VULKAN_HPP_DEFAULT_DISPATCHER.vkQueuePresentKHR(impl_->graphicsQueue, &presentInfo);
	if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR)
		impl_->swapchainDirty = true;
	impl_->frameIndex = (impl_->frameIndex + 1) % Impl::MAX_FRAMES_IN_FLIGHT;
	impl_->nvrhiDevice->runGarbageCollection();

	return (res == VK_SUCCESS || res == VK_SUBOPTIMAL_KHR);
}

void VulkanContext::waitIdle()
{
	if (impl_->device != VK_NULL_HANDLE)
	{
		VULKAN_HPP_DEFAULT_DISPATCHER.vkDeviceWaitIdle(impl_->device);
		if (impl_->nvrhiDevice)
			impl_->nvrhiDevice->runGarbageCollection();
	}
}

bool VulkanContext::isValid() const
{
	return impl_->valid;
}

bool VulkanContext::isHeadless() const
{
	return impl_->desc.headless;
}

std::string VulkanContext::gpuName() const
{
	return impl_->gpuNameStr;
}

nvrhi::IDevice *VulkanContext::device() const
{
	return impl_->nvrhiDevice.Get();
}

nvrhi::ICommandList *VulkanContext::commandList() const
{
	return impl_->commandLists[impl_->frameIndex].Get();
}

nvrhi::ITexture *VulkanContext::currentBackbuffer() const
{
	if (impl_->desc.headless || impl_->currentImageIndex >= impl_->swapchainTextures.size())
		return nullptr;
	return impl_->swapchainTextures[impl_->currentImageIndex].Get();
}

nvrhi::IFramebuffer *VulkanContext::currentBackbufferFramebuffer() const
{
	if (impl_->desc.headless || impl_->currentImageIndex >= impl_->swapchainFramebuffers.size())
		return nullptr;
	return impl_->swapchainFramebuffers[impl_->currentImageIndex].Get();
}

nvrhi::Format VulkanContext::swapchainFormat() const
{
	return impl_->nvrhiSwapchainFormat;
}

uint32 VulkanContext::swapchainWidth() const
{
	return impl_->swapWidth;
}

uint32 VulkanContext::swapchainHeight() const
{
	return impl_->swapHeight;
}

uint32 VulkanContext::validationErrorCount() const
{
	return impl_->nvrhiCallback.errorCount;
}

}
