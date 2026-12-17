#ifndef CLASS_VERYA_EDITOR_SESSION
#define CLASS_VERYA_EDITOR_SESSION

#include <verya/animation/KeyframeTimeline.h>
#include <verya/animation/TweenSystem.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/HotReload.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Time.h>
#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <verya/editor/CommandBus.h>
#include <verya/export/GameExporter.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/DebugDraw2D.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/video/VideoPlayer.h>
#include <nlohmann/json.hpp>
#include <string>

namespace verya {

enum class PlayState : uint8
{
	EDITING = 0,
	PLAYING,
	PAUSED
};

struct AssetImportResult
{
	bool success = false;
	std::string virtualPath;
	std::string errorMessage;
};

struct AssetRenameResult
{
	bool success = false;
	std::string newVirtualPath;
	std::string errorMessage;
};

struct ProjectDeleteResult
{
	bool success = false;
	std::string errorMessage;
};

struct FileOpResult
{
	bool success = false;
	std::string resultPath;
	std::string errorMessage;
};

class EditorSettings;

/// Core headless editor session driving all GUI, CLI, and Lua automation operations through CommandBus
class EditorSession
{
  public:
	EditorSession();
	~EditorSession();

	std::string version() const { return "0.2.0"; }

	/// Project operations
	bool createProject(const std::string &projectDir, const std::string &projectName = "NewVeryaProject");
	bool openProject(const std::string &projectDir);
	void closeProject();
	ProjectDeleteResult deleteProject(const std::string &projectDir, EditorSettings *settings = nullptr);
	bool hasProject() const { return !projectDir_.empty(); }
	size_t scanAssets();

	/// Unsaved state tracking
	bool hasUnsavedChanges() const;
	void markSaved();

	/// Scene operations
	void newScene(const std::string &sceneName = "MainScene");
	bool loadScene(const std::string &relativeOrFullPath);
	bool saveScene(const std::string &relativeOrFullPath = "");
	bool createSceneFile(const std::string &sceneName, const std::string &relativePath = "");
	bool renameScene(const std::string &newSceneName);

	/// Asset & File System management (undoable via CommandBus)
	AssetImportResult importAsset(const std::string &sourceFilePath, const std::string &targetSubdir = "");
	AssetRenameResult renameAsset(const std::string &oldVirtualPath, const std::string &newNameOrPath);
	FileOpResult createFolder(const std::string &virtualPath);
	FileOpResult createFile(const std::string &virtualPath, const std::string &initialContent = "");
	FileOpResult deletePath(const std::string &virtualPath);
	FileOpResult movePath(const std::string &srcVirtualPath, const std::string &dstVirtualPath);
	FileOpResult copyPath(const std::string &srcVirtualPath, const std::string &dstVirtualPath);

	/// Undoable/redoable entity & component commands
	Entity createEntity(const std::string &name = "Entity", Entity parent = INVALID_ENTITY);
	bool deleteEntity(Entity entity);
	bool renameEntity(Entity entity, const std::string &newName);
	bool setEntityActive(Entity entity, bool active);
	bool changeEntityType(Entity entity, const std::string &presetType);
	std::string serializeEntityClipboard(Entity entity) const;
	Entity pasteEntityClipboard(const std::string &jsonSnapshot, Entity parent = INVALID_ENTITY, Vec2 positionOffset = Vec2(24.0f, 24.0f));
	bool setEntityParent(Entity child, Entity newParent);
	bool setComponent(Entity entity, const std::string &typeName, const nlohmann::json &fields);
	bool removeComponent(Entity entity, const std::string &typeName);
	bool setLighting(const LightingEnvironment &lighting);
	bool setPostProcess(const PostProcessSettings &postProcess);

	/// Prefabs
	bool savePrefab(Entity rootEntity, const std::string &relativeOrFullPath);
	Entity instantiatePrefab(const std::string &relativeOrFullPath, Entity parent = INVALID_ENTITY);

	/// Undo / Redo
	bool undo();
	bool redo();

	/// Play-In-Editor simulation controls
	void play();
	void pause();
	void stop();
	void stepSimulation(float dt);

	/// Export standalone game
	ExportResult exportGame(const std::string &outputDir, const std::string &exeName = "");

	/// Resolve project path helper
	std::string resolveProjectPath(const std::string &relativeOrFullPath) const;

	Scene &scene() { return scene_; }
	const Scene &scene() const { return scene_; }
	CommandBus &commandBus() { return commandBus_; }
	AssetDatabase &assetDb() { return assetDb_; }
	VFS &vfs() { return vfs_; }
	Input &input() { return input_; }
	PhysicsWorld2D &physics() { return physics_; }
	ParticleSystem &particles() { return particles_; }
	AudioEngine &audio() { return audio_; }
	LuaEngine &lua() { return lua_; }
	HotReloadManager &hotReload() { return hotReload_; }
	AnimationLibrary &animationLibrary() { return animLib_; }
	TweenSystem &tweens() { return tweens_; }
	VideoSystem &videos() { return videos_; }

	PlayState playState() const { return playState_; }
	const std::string &projectDir() const { return projectDir_; }
	const std::string &projectName() const { return projectName_; }
	const std::string &currentScenePath() const { return currentScenePath_; }

	/// Internal path update helper used by undoable RenameAssetCmd
	void updateCurrentScenePathInternal(const std::string &newVirtualPath) { currentScenePath_ = newVirtualPath; }

	void setSelectedEntity(Entity e) { selectedEntity_ = e; }
	Entity selectedEntity() const { return selectedEntity_; }
	DebugDrawFlags &debugDrawFlags() { return debugFlags_; }
	const DebugDrawFlags &debugDrawFlags() const { return debugFlags_; }

  private:
	std::string projectDir_;
	std::string projectName_ = "UntitledProject";
	std::string currentScenePath_ = "scenes/main.vscene";

	Scene scene_;
	CommandBus commandBus_;
	AssetDatabase assetDb_;
	VFS vfs_;
	HotReloadManager hotReload_;

	Input input_;
	PhysicsWorld2D physics_;
	ParticleSystem particles_;
	AudioEngine audio_;
	AnimationLibrary animLib_;
	TweenSystem tweens_;
	VideoSystem videos_;
	Time clock_;
	LuaEngine lua_;
	std::string prePlaySceneSnapshot_;
	PlayState playState_ = PlayState::EDITING;

	Entity selectedEntity_ = INVALID_ENTITY;
	DebugDrawFlags debugFlags_;
	uint64 savedRevision_ = 0;
	bool manualDirty_ = false;
};

}

#endif
