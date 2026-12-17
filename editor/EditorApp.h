#ifndef CLASS_VERYA_EDITOR_APP
#define CLASS_VERYA_EDITOR_APP

#include "ImGuiNvrhiBackend.h"
#include <verya/assets/AssetManager.h>
#include <verya/core/Time.h>
#include <verya/editor/EditorRegistries.h>
#include <verya/editor/EditorSession.h>
#include <verya/editor/EditorSettings.h>
#include <verya/editor/VideoRecorder.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/ChunkStreamer.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/RenderPipeline2D.h>
#include <verya/graphics/Tilemap.h>
#include <verya/platform/Window.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/video/VideoPlayer.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct ImDrawList;
struct ImVec2;

namespace verya {

/// Dear ImGui Docking GUI frontend over EditorSession (bilingual ZH/EN, Launcher, Settings Center, Debug Panels)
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

	enum class ViewportToolMode : uint8
	{
		MOVE = 0,
		ROTATE,
		SCALE,
		SHEAR
	};

	enum class GizmoAxis : uint8
	{
		NONE = 0,
		X,
		Y,
		XY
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
		BROWSE_SETTINGS_EXPORT_DIR,
		CAPTURE_SCREENSHOT_PNG,
		RECORD_VIDEO_AVI,
		RECORD_PNG_SEQ_DIR
	};

	struct CachedTilemap
	{
		std::string resolvedPath;
		TilemapData data;
		ChunkStreamer streamer;
	};

	void initRegistries();
	void saveModuleVisibilitySettings();
	void saveShortcutSettings();
	void buildBaseThemeStyle();
	void applyUiScale();
	void pollContentScale();
	bool isChordTriggered(const KeyChord &chord) const;
	void handleShortcuts();
	void applyWindowMode(WindowMode mode);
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

	void enableFullTitleBarDockDrag();
	void checkChildBlankRightClick(const std::string &moduleId);
	void drawPanelBlankContextMenu(const std::string &moduleId, const std::function<void()> &extraItems = {});
	void drawDeleteModalFooter(bool &outCancel, bool &outConfirm);
	void drawAssetTypeIcon(AssetType type, bool isFolder, float size, const ImVec2 &screenPos, ImDrawList *dl) const;
	void drawAssetTypeIconInline(AssetType type, bool isFolder, float size) const;
	void openDeleteProjectModal(const std::string &name, const std::string &path);
	void openDeleteEntityModal(Entity entity);
	void openAddScriptModal(Entity entity);
	void renderEntityContextMenuItems(const std::string &scope, Entity target);
	std::vector<Entity> collectWorldEntitiesAt(const Vec2 &worldPos) const;
	void focusViewportOnSelection();
	void drawViewportRulersAndGrid(const Vec2 &imgMin, const Vec2 &avail, const Vec2 &fbScale);
	void drawViewportGizmoOverlay(const Vec2 &imgMin, const Vec2 &avail, const Vec2 &fbScale);

	void drawProjectManager();
	void drawMenuBar();
	void drawViewportPanel();
	void drawHierarchyPanel();
	void drawInspectorPanel();
	void drawFileSystemPanel();
	void drawConsolePanel();
	void drawProfilerPanel();
	void drawAudioDebugPanel();
	void drawRenderDebugPanel();
	void drawTimelinePanel();

	void drawNewProjectModal();
	void drawSettingsModal();
	void drawUnsavedChangesModal();
	void drawNewSceneModal();
	void drawRenameSceneModal();
	void drawRenameAssetModal();
	void drawExportModal();
	void drawMissingProjectModal();
	void drawDeleteProjectModal();
	void drawDeleteEntityModal();
	void drawAddScriptModal();
	void drawDeleteFileModal();
	void drawCreateFsItemModal();
	void drawTexturePreviewModal();
	void drawVideoPreviewModal();

	void navigateFsTo(const std::string &dirVirtualPath, bool recordHistory = true);
	void openFsPathAction(const std::string &virtualPath, bool isDirectory);
	void requestDeleteFsPaths(const std::vector<std::string> &paths);
	void pasteFsClipboard(const std::string &destDir);

	bool drawEyeIconButton(const char *id, bool visible, float heightPx, const char *tooltip);
	bool drawWindowCloseButton(const char *id, float btnW, float btnH, const char *tooltip);

	EditorSession session_;
	EditorSettings settings_;
	EditorModuleRegistry moduleRegistry_;
	ShortcutRegistry shortcutRegistry_;
	ContextMenuRegistry contextMenuRegistry_;
	VideoRecorder videoRecorder_;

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
	bool focusConsoleTabNextFrame_ = false;
	bool fsCollapseAllRequested_ = false;
	bool autoScrollConsole_ = true;

	EditorMode mode_ = EditorMode::PROJECT_MANAGER;
	ViewportToolMode toolMode_ = ViewportToolMode::MOVE;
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
	Vec4 swapchainClearColor_{ 0.09f, 0.10f, 0.12f, 1.00f };
	Vec4 accentColor_{ 0.24f, 0.56f, 0.94f, 1.00f };
	Vec4 dangerColor_{ 0.78f, 0.24f, 0.24f, 1.00f };
	Vec4 successColor_{ 0.20f, 0.66f, 0.38f, 1.00f };

	// Viewport interaction state
	bool gizmoDragging_ = false;
	GizmoAxis gizmoActiveAxis_ = GizmoAxis::NONE;
	GizmoAxis gizmoHoveredAxis_ = GizmoAxis::NONE;
	bool viewportSnapToGrid_ = false;
	float viewportSnapStep_ = 16.0f;
	Entity viewportHoveredEntity_ = INVALID_ENTITY;
	Vec2 viewportMouseWorld_{ 0.0f, 0.0f };
	bool viewportMouseInside_ = false;
	float lastVpToolbarH_ = 0.0f;
	Vec2 gizmoDragStartWorld_{ 0.0f, 0.0f };
	Transform2DComponent gizmoStartTransform_{};
	Vec2 rightClickLastScreen_{ -1000.0f, -1000.0f };
	std::vector<Entity> rightClickCandidates_;
	size_t rightClickCycleIdx_ = 0;
	bool openViewportEntityCtx_ = false;

	// Audio & Render debug state
	RenderDebugView renderDebugView_ = RenderDebugView::FINAL;
	bool applyDebugViewToViewport_ = false;
	bool bypassLighting_ = false;
	bool bypassPostProcess_ = false;
	std::string captureFeedbackMsg_;
	std::string audioFeedbackMsg_;
	std::string audioPreviewPath_;
	std::string capturingShortcutId_;
	std::string shortcutErrorMsg_;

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
	std::string entityClipboardJson_;

	// Modals & dialog states (every modal uses a one-shot open flag to guarantee reliable close)
	bool showNewProjectModal_ = false;
	bool openNewProjectPopup_ = false;
	char newProjNameBuf_[128] = "MyVeryaGame";
	char newProjDirBuf_[260] = "";
	std::string newProjError_;
	std::string launcherError_;

	bool showMissingProjModal_ = false;
	bool openMissingProjPopup_ = false;
	std::string missingProjPath_;
	std::string missingProjName_;

	bool showDeleteProjModal_ = false;
	bool openDeleteProjPopup_ = false;
	std::string deleteProjPath_;
	std::string deleteProjName_;
	std::string deleteProjError_;

	bool showSettingsModal_ = false;
	bool openSettingsPopup_ = false;
	int settingsCategory_ = 0;
	bool confirmClearRecent_ = false;
	char settingsDefaultProjBuf_[260] = "";
	char settingsDefaultExportBuf_[260] = "dist";

	bool showUnsavedModal_ = false;
	bool openUnsavedPopup_ = false;
	PendingAction pendingAction_ = PendingAction::NONE;
	std::string pendingActionPath_;
	DeferredDialogRequest pendingDialog_ = DeferredDialogRequest::NONE;

	bool showNewSceneModal_ = false;
	bool openNewScenePopup_ = false;
	char newSceneNameBuf_[128] = "Level1";
	char newScenePathBuf_[260] = "";
	std::string newSceneError_;

	bool showRenameSceneModal_ = false;
	bool openRenameScenePopup_ = false;
	char renameSceneNameBuf_[128] = "";
	bool renameSceneFileAlso_ = true;
	std::string renameSceneError_;

	bool showRenameAssetModal_ = false;
	bool openRenameAssetPopup_ = false;
	std::string renameAssetOldPath_;
	char renameAssetNewBuf_[260] = "";
	std::string renameAssetError_;

	bool showDeleteEntityModal_ = false;
	bool openDeleteEntityPopup_ = false;
	Entity deleteEntityTarget_ = INVALID_ENTITY;
	std::string deleteEntityName_;

	bool showAddScriptModal_ = false;
	bool openAddScriptPopup_ = false;
	Entity addScriptTarget_ = INVALID_ENTITY;
	char addScriptPathBuf_[260] = "scripts/player.lua";

	bool showExportModal_ = false;
	bool openExportPopup_ = false;
	char exportDirBuf_[260] = "dist";
	char exportNameBuf_[128] = "VeryaGame";
	std::string exportStatus_;

	Entity renameEntityTarget_ = INVALID_ENTITY;
	char renameEntityBuf_[128] = "";
	bool openRenameEntityPopup_ = false;
	std::string pendingBlankCtxModule_;

	// Explorer-style File System panel state
	std::string fsCurrentDir_;
	std::vector<std::string> fsBackHistory_;
	std::vector<std::string> fsForwardHistory_;
	std::vector<std::string> fsSelectedPaths_;
	std::string fsLastClickedPath_;
	std::vector<std::string> fsClipboardPaths_;
	bool fsClipboardIsCut_ = false;
	bool fsTreeSyncNeeded_ = false;
	std::unordered_set<std::string> fsExpandedSet_;

	bool showDeleteFsModal_ = false;
	bool openDeleteFsPopup_ = false;
	std::vector<std::string> deleteFsTargets_;

	bool showCreateFsModal_ = false;
	bool openCreateFsPopup_ = false;
	bool createFsIsFolder_ = true;
	std::string createFsParentDir_;
	char createFsNameBuf_[128] = "";
	std::string createFsError_;

	bool showTexPreviewModal_ = false;
	bool openTexPreviewPopup_ = false;
	std::string texPreviewPath_;
	Texture2D texPreviewGpu_;

	bool showVideoPreviewModal_ = false;
	bool openVideoPreviewPopup_ = false;
	std::string videoPreviewPath_;
	VideoPlayer videoPreviewPlayer_;

	// Timeline editor state
	int timelineSelectedTrack_ = 0;
	int timelineSelectedKey_ = -1;
	int timelineDraggingKey_ = -1;
};

}

#endif
