#ifndef CLASS_VERYA_LUA_ENGINE
#define CLASS_VERYA_LUA_ENGINE

#include <verya/assets/AssetDatabase.h>
#include <verya/assets/VFS.h>
#include <verya/core/Types.h>
#include <verya/ecs/Scene.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct lua_State;

namespace verya {

class Input;
class PhysicsWorld2D;
class AudioEngine;
class ParticleSystem;
class Time;
class TweenSystem;
class VideoSystem;
struct UIEvent;

struct LuaErrorRecord
{
	Entity entity = INVALID_ENTITY;
	std::string scriptPath;
	int32 line = 0;
	std::string message;
};

/// Lua 5.4 runtime with per-entity script isolation and exact file:line error reporting
class LuaEngine
{
  public:
	LuaEngine();
	~LuaEngine();

	LuaEngine(const LuaEngine &) = delete;
	LuaEngine &operator=(const LuaEngine &) = delete;

	bool initialize();
	void shutdown();

	/// Binds engine subsystems exposed to `verya.*` Lua API
	void bindSubsystems(
	    Scene *scene,
	    VFS *vfs,
	    AssetDatabase *assetDb,
	    Input *input,
	    PhysicsWorld2D *physics,
	    AudioEngine *audio,
	    ParticleSystem *particles,
	    Time *time,
	    TweenSystem *tweens = nullptr,
	    VideoSystem *videos = nullptr);

	/// Executes an arbitrary Lua chunk with isolated error handling
	bool executeString(const std::string &code, const std::string &chunkName = "chunk.lua");

	/// Initializes ScriptComponent instances for entities in the active scene
	void startSceneScripts();
	/// Invokes `onUpdate(dt)` on all active non-errored script instances
	void update(float dt);
	/// Invokes `onFixedUpdate(dt)` on all active non-errored script instances
	void fixedUpdate(float fixedDt);
	/// Invokes collision/trigger hooks on attached script instances
	void dispatchCollision(Entity entity, Entity other, bool isSensor, bool began);
	/// Invokes `onAnimationEvent(eventName, payload)`
	void dispatchAnimationEvent(Entity entity, const std::string &eventName, const std::string &payload);
	/// Invokes `onUIEvent(elementName, action, eventType)` on all active scripts
	void dispatchUIEvent(const UIEvent &ev);
	/// Hot-reloads any script instance matching virtualPath
	void reloadScript(const std::string &virtualPath);

	bool isInstanceErrored(Entity entity) const;
	const std::vector<LuaErrorRecord> &errors() const { return errors_; }
	void clearErrors() { errors_.clear(); }
	lua_State *state() const;

  private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	std::vector<LuaErrorRecord> errors_;
};

}

#endif
