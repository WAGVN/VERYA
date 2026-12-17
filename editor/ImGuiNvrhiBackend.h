#ifndef CLASS_VERYA_IMGUI_NVRHI_BACKEND
#define CLASS_VERYA_IMGUI_NVRHI_BACKEND

#include <verya/core/Types.h>
#include <verya/rhi/Texture2D.h>
#include <imgui.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <string>

namespace verya {

/// Pure-2D Dear ImGui renderer backend using NVRHI over Vulkan (zero depth buffer)
class ImGuiNvrhiBackend
{
  public:
	ImGuiNvrhiBackend();
	~ImGuiNvrhiBackend();

	ImGuiNvrhiBackend(const ImGuiNvrhiBackend &) = delete;
	ImGuiNvrhiBackend &operator=(const ImGuiNvrhiBackend &) = delete;

	bool initialize(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList, const std::string &shaderDir = "");
	void shutdown();

	bool rebuildFontAtlas(nvrhi::IDevice *device, nvrhi::ICommandList *cmdList);
	void clearTextureBindingCache();
	void renderDrawData(ImDrawData *drawData, nvrhi::ICommandList *cmdList, nvrhi::IFramebuffer *targetFramebuffer);

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	Texture2D fontTexture_;
};

}

#endif
