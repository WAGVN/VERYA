#include <verya/core/CrashHandler.h>
#include <verya/core/Log.h>
#include <verya/core/Time.h>
#include <verya/platform/Input.h>
#include <verya/platform/Window.h>
#include <verya/rhi/VulkanContext.h>
#include <nvrhi/utils.h>
#include <string>

int main(int argc, char **argv)
{
	verya::CrashHandler::install("logs");
	VERYA_LOG_INFO("Runtime", "Verya Runtime starting...");

	int maxSmokeFrames = -1;
	for (int i = 1; i < argc; ++i)
	{
		if (std::string(argv[i]) == "--smoke-frames" && i + 1 < argc)
			maxSmokeFrames = std::stoi(argv[++i]);
	}

	verya::Window window;
	verya::WindowDesc winDesc;
	winDesc.title = "Verya Runtime";
	winDesc.visible = (maxSmokeFrames < 0);
	if (!window.create(winDesc))
		return 1;

	verya::Input input;
	input.attachToWindow(window.nativeHandle());

	verya::VulkanContext rhi;
	verya::VulkanContextDesc rhiDesc;
	rhiDesc.appName = "VeryaRuntime";
	rhiDesc.window = &window;
	if (!rhi.initialize(rhiDesc))
		return 1;

	verya::Time clock;
	int frame = 0;
	while (!window.shouldClose())
	{
		window.pollEvents();
		input.beginFrame();
		clock.tick();

		if (window.consumeResizedFlag() && !window.isMinimized())
			rhi.resizeSwapchain(window.framebufferWidth(), window.framebufferHeight());

		if (!window.isMinimized() && rhi.beginFrame())
		{
			auto *cmd = rhi.commandList();
			cmd->open();
			nvrhi::utils::ClearColorAttachment(cmd, rhi.currentBackbufferFramebuffer(), 0, nvrhi::Color(0.08f, 0.10f, 0.14f, 1.0f));
			cmd->close();
			rhi.device()->executeCommandList(cmd);
			rhi.endFrame();
		}

		++frame;
		if (maxSmokeFrames >= 0 && frame >= maxSmokeFrames)
			break;
	}

	rhi.waitIdle();
	rhi.shutdown();
	window.destroy();
	return 0;
}
