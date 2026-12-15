#ifndef CLASS_VERYA_EDITOR_SESSION
#define CLASS_VERYA_EDITOR_SESSION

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
#include <nlohmann/json.hpp>
#include <string>

namespace verya {

enum class PlayState : uint8
{
	EDITING = 0,
	PLAYING,
	PAUSED
};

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
	size_t scanAssets();

	/// Scene operations
	void newScene(const std::string &sceneName = "MainScene");
	bool loadScene(const std::string &relativeOrFullPath);
	bool saveScene(const std::string &relativeOrFullPath = "");

	/// Undoable/redoable entity & component commands
	Entity createEntity(const std::string &name = "Entity", Entity parent = INVALID_ENTITY);
	bool deleteEntity(Entity entity);
	bool renameEntity(Entity entity, const std::string &newName);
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

	PlayState playState() const { return playState_; }
	const std::string &projectDir() const { return projectDir_; }
	const std::string &projectName() const { return projectName_; }
	const std::string &currentScenePath() const { return currentScenePath_; }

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
	Time clock_;
	LuaEngine lua_;
	std::string prePlaySceneSnapshot_;
	PlayState playState_ = PlayState::EDITING;

	Entity selectedEntity_ = INVALID_ENTITY;
	DebugDrawFlags debugFlags_;
};

}

#endif
