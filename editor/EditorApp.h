#ifndef CLASS_VERYA_EDITOR_APP
#define CLASS_VERYA_EDITOR_APP

#include "ImGuiNvrhiBackend.h"
#include <verya/core/Time.h>
#include <verya/editor/EditorSession.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/platform/Window.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/VulkanContext.h>
#include <string>

namespace verya {

/// Dear ImGui Docking GUI frontend over EditorSession (bilingual ZH/EN, all mutations via CommandBus)
class EditorApp
{
  public:
	EditorApp() = default;
	~EditorApp();

	int run(int argc, char **argv);

  private:
	void drawMenuBar();
	void drawViewportPanel();
	void drawHierarchyPanel();
	void drawInspectorPanel();
	void drawAssetBrowserPanel();
	void drawConsolePanel();
	void drawExportModal();

	EditorSession session_;
	Window window_;
	VulkanContext rhi_;
	ImGuiNvrhiBackend imguiBackend_;
	Renderer2D renderer_;
	Shadow2DSystem shadowSys_;
	Lighting2DPass lightingPass_;
	PostProcessPass postProcessPass_;
	TextRenderer textRenderer_;
	RenderTarget2D viewportGBuffer_;
	RenderTarget2D viewportShadow_;
	RenderTarget2D viewportLit_;
	RenderTarget2D viewportFinal_;

	Camera2D editorCamera_{ 800, 600 };
	Time clock_;
	char luaReplBuf_[512] = {};
	char exportDirBuf_[260] = "dist";
	char exportNameBuf_[128] = "VeryaGame";
	bool showExportModal_ = false;
	std::string exportStatus_;
	int logFilterLevel_ = 0;
	char logModuleFilter_[64] = "";
};

}

#endif
