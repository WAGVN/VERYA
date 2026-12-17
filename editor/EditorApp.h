#ifndef CLASS_VERYA_EDITOR_APP
#define CLASS_VERYA_EDITOR_APP

#include "ImGuiNvrhiBackend.h"
#include <verya/assets/AssetManager.h>
#include <verya/core/Time.h>
#include <verya/editor/EditorSession.h>
#include <verya/editor/EditorSettings.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/ChunkStreamer.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/RenderPipeline2D.h>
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

/// Dear ImGui Docking GUI frontend over EditorSession (bilingual ZH/EN, Launcher, Settings Center)
class EditorApp
{
  public:
	EditorApp() = default;
	~EditorApp();

	int run(int argc, char **argv);

  private:
	enum class EditorMode : uint8
	{
		PROJECT_MANAGER = 0,
		WORKSPACE
	};

	enum class PendingAction : uint8
	{
		NONE = 0,
		NEW_PROJECT,
		OPEN_PROJECT_DIALOG,
		OPEN_PROJECT_PATH,
		RETURN_TO_LAUNCHER,
		NEW_SCENE,
		OPEN_SCENE_DIALOG,
		OPEN_SCENE_PATH,
		EXIT_APP
	};

	enum class DeferredDialogRequest : uint8
	{
		NONE = 0,
		OPEN_PROJECT,
		OPEN_SCENE,
		SAVE_SCENE_AS,
		IMPORT_ASSET,
		BROWSE_NEW_PROJECT_DIR,
		BROWSE_EXPORT_DIR,
		BROWSE_SETTINGS_PROJECT_DIR,
		BROWSE_SETTINGS_EXPORT_DIR
	};

	struct CachedTilemap
	{
		std::string resolvedPath;
		TilemapData data;
		ChunkStreamer streamer;
	};

	void buildBaseThemeStyle();
	void applyUiScale();
	void pollContentScale();
	void handleShortcuts();
	void updateWindowTitle();
	void *nativeWindowHandle() const;

	void setupDefaultDockLayout(uint32 dockspaceId);
	void ensureViewportRenderTargets(uint32 w, uint32 h);
	ResolvedSpriteTextures resolveEditorTexture(const AssetRef &albedoRef, const AssetRef &normalRef);
	void submitEditorTilemaps();

	void enterWorkspaceWithProject(const std::string &dir);
	void requestGuardedAction(PendingAction action, const std::string &targetPath = "");
	void executePendingAction(PendingAction action, const std::string &targetPath);
	void promptOpenProjectDialog();
	void promptOpenSceneDialog();
	void promptImportAssetDialog();
	void processDeferredFileDialog();
	void syncExportBufferFromSettings();

	void drawProjectManager();
	void drawMenuBar();
	void drawViewportPanel();
	void drawHierarchyPanel();
	void drawInspectorPanel();
	void drawAssetBrowserPanel();
	void drawConsolePanel();
	void drawProfilerPanel();

	void drawNewProjectModal();
	void drawSettingsModal();
	void drawUnsavedChangesModal();
	void drawNewSceneModal();
	void drawRenameSceneModal();
	void drawRenameAssetModal();
	void drawExportModal();
	void drawMissingProjectModal();

	bool drawGearIconButton(const char *id, float heightPx, const char *tooltip);

	EditorSession session_;
	EditorSettings settings_;
	Window window_;
	VulkanContext rhi_;
	ImGuiNvrhiBackend imguiBackend_;
	RenderPipeline2D pipeline_;
	AssetManager assetManager_;
	std::unique_ptr<SDFFont> defaultFont_;
	std::unordered_map<uint64, CachedTilemap> tilemapCache_;

	RenderTarget2D screenshotRT_;
	uint32 desiredVpW_ = 800;
	uint32 desiredVpH_ = 600;
	bool dockLayoutInitialized_ = false;
	bool resetDockRequested_ = false;
	bool autoScrollConsole_ = true;

	EditorMode mode_ = EditorMode::PROJECT_MANAGER;
	bool hasPersistedDirtyState_ = false;
	bool allowExitWithoutPrompt_ = false;

	Camera2D editorCamera_{ 800, 600 };
	Time clock_;
	std::array<float, 120> frameTimeHistory_{};
	size_t frameHistoryIdx_ = 0;
	ImGuiStyle baseStyle_{};
	float dpiScale_ = 1.0f;
	float appliedUiScale_ = 1.0f;
	bool usingTtfFont_ = false;
	ImVec4 swapchainClearColor_{ 0.09f, 0.10f, 0.12f, 1.00f };
	ImVec4 accentColor_{ 0.24f, 0.56f, 0.94f, 1.00f };
	ImVec4 dangerColor_{ 0.78f, 0.24f, 0.24f, 1.00f };
	ImVec4 successColor_{ 0.20f, 0.66f, 0.38f, 1.00f };

	// Filters & search buffers
	char recentSearchBuf_[128] = "";
	char hierarchySearchBuf_[128] = "";
	char assetSearchBuf_[128] = "";
	std::string selectedAssetPath_;
	std::string assetFeedbackMsg_;
	bool assetFeedbackIsError_ = false;
	char luaReplBuf_[512] = "";
	int logFilterLevel_ = 0;
	char logModuleFilter_[64] = "";

	// Modals & dialog states
	bool showNewProjectModal_ = false;
	char newProjNameBuf_[128] = "MyVeryaGame";
	char newProjDirBuf_[260] = "";
	std::string newProjError_;
	std::string launcherError_;

	bool showMissingProjModal_ = false;
	std::string missingProjPath_;
	std::string missingProjName_;

	bool showSettingsModal_ = false;
	int settingsCategory_ = 0;
	bool confirmClearRecent_ = false;
	char settingsDefaultProjBuf_[260] = "";
	char settingsDefaultExportBuf_[260] = "dist";

	bool showUnsavedModal_ = false;
	PendingAction pendingAction_ = PendingAction::NONE;
	std::string pendingActionPath_;
	DeferredDialogRequest pendingDialog_ = DeferredDialogRequest::NONE;

	bool showNewSceneModal_ = false;
	char newSceneNameBuf_[128] = "Level1";
	char newScenePathBuf_[260] = "";
	std::string newSceneError_;

	bool showRenameSceneModal_ = false;
	char renameSceneNameBuf_[128] = "";
	bool renameSceneFileAlso_ = true;
	std::string renameSceneError_;

	bool showRenameAssetModal_ = false;
	std::string renameAssetOldPath_;
	char renameAssetNewBuf_[260] = "";
	std::string renameAssetError_;

	char renameEntityBuf_[128] = "";
	bool openRenameEntityPopup_ = false;
	Entity renameEntityTarget_ = INVALID_ENTITY;

	bool showExportModal_ = false;
	char exportDirBuf_[260] = "dist";
	char exportNameBuf_[128] = "VeryaGame";
	std::string exportStatus_;
};

}

#endif
