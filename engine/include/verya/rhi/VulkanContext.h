#ifndef CLASS_VERYA_VULKAN_CONTEXT
#define CLASS_VERYA_VULKAN_CONTEXT

#include <verya/core/Types.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <string>

namespace verya {

class Window;

/// Configuration for initializing the NVRHI Vulkan context
struct VulkanContextDesc
{
	std::string appName = "Verya2D";
	bool headless = false;
#ifdef NDEBUG
	bool enableValidation = false;
#else
	bool enableValidation = true;
#endif
	bool vsync = true;
	Window *window = nullptr;
};

/// Owns Vulkan instance/device/swapchain and exposes the NVRHI IDevice for pure 2D rendering
class VulkanContext
{
  public:
	VulkanContext();
	~VulkanContext();

	VulkanContext(const VulkanContext &) = delete;
	VulkanContext &operator=(const VulkanContext &) = delete;

	/// Initializes Vulkan + NVRHI (windowed or headless offscreen)
	bool initialize(const VulkanContextDesc &desc);
	/// Destroys all Vulkan and NVRHI resources
	void shutdown();

	/// Resizes the swapchain after a window framebuffer resize
	bool resizeSwapchain(int32 width, int32 height);

	/// Acquires the next swapchain image and prepares frame command execution
	bool beginFrame();
	/// Submits pending frame synchronization and presents the swapchain image
	bool endFrame();

	/// Waits for GPU idle
	void waitIdle();

	bool isValid() const;
	bool isHeadless() const;
	std::string gpuName() const;

	nvrhi::IDevice *device() const;
	nvrhi::ICommandList *commandList() const;
	nvrhi::ITexture *currentBackbuffer() const;
	nvrhi::IFramebuffer *currentBackbufferFramebuffer() const;
	nvrhi::Format swapchainFormat() const;
	uint32 swapchainWidth() const;
	uint32 swapchainHeight() const;
	uint32 validationErrorCount() const;

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

}

#endif
