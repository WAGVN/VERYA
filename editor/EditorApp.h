#ifndef CLASS_VERYA_EDITOR_APP
#define CLASS_VERYA_EDITOR_APP

#include "ImGuiNvrhiBackend.h"
#include <verya/core/Time.h>
#include <verya/editor/EditorSession.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/ChunkStreamer.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/graphics/Tilemap.h>
#include <verya/platform/Window.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <array>
#include <memory>
#include <string>
#include <unordered_map>

namespace verya {

/// Dear ImGui Docking GUI frontend over EditorSession (bilingual ZH/EN, all mutations via CommandBus)
class EditorApp
{
  public:
	EditorApp() = default;
	~EditorApp();

	int run(int argc, char **argv);

  private:
	struct CachedTilemap
	{
		std::string resolvedPath;
		TilemapData data;
		ChunkStreamer streamer;
	};

	void applyEditorTheme();
	void setupDefaultDockLayout(uint32 dockspaceId);
	void ensureViewportRenderTargets(uint32 w, uint32 h);
	Texture2D *loadTextureByPath(const std::string &vpath);
	ResolvedSpriteTextures resolveEditorTexture(const AssetRef &albedoRef, const AssetRef &normalRef);
	void submitEditorTilemaps();

	void drawMenuBar();
	void drawViewportPanel();
	void drawHierarchyPanel();
	void drawInspectorPanel();
	void drawAssetBrowserPanel();
	void drawConsolePanel();
	void drawProfilerPanel();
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
	std::unique_ptr<SDFFont> defaultFont_;
	Texture2D ellipseShadowTex_;
	nvrhi::CommandListHandle uploadCmd_;

	std::unordered_map<std::string, std::unique_ptr<Texture2D>> textureCache_;
	std::unordered_map<UUID, Texture2D *> uuidTexCache_;
	std::unordered_map<std::string, Texture2D *> hintTexCache_;
	std::unordered_map<uint64, CachedTilemap> tilemapCache_;

	RenderTarget2D viewportGBuffer_;
	RenderTarget2D viewportShadow_;
	RenderTarget2D viewportLit_;
	RenderTarget2D viewportFinal_;
	RenderTarget2D screenshotRT_;
	uint32 desiredVpW_ = 800;
	uint32 desiredVpH_ = 600;
	bool dockLayoutInitialized_ = false;
	bool showGrid_ = true;
	bool autoScrollConsole_ = true;

	Camera2D editorCamera_{ 800, 600 };
	Time clock_;
	std::array<float, 120> frameTimeHistory_{};
	size_t frameHistoryIdx_ = 0;

	char hierarchySearchBuf_[128] = "";
	char assetSearchBuf_[128] = "";
	char luaReplBuf_[512] = "";
	char exportDirBuf_[260] = "dist";
	char exportNameBuf_[128] = "VeryaGame";
	bool showExportModal_ = false;
	std::string exportStatus_;
	int logFilterLevel_ = 0;
	char logModuleFilter_[64] = "";
};

}

#endif
