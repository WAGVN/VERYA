#include <verya/scripting/LuaEngine.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/core/Time.h>
#include <verya/ecs/Prefab.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/ui/UISystem.h>

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_map>

namespace verya {

namespace {

struct ScriptInstance
{
	int envRef = LUA_NOREF;
	std::string scriptPath;
	bool initialized = false;
	bool errored = false;
};

struct LuaContextBridge
{
	LuaEngine *engine = nullptr;
	Scene *scene = nullptr;
	VFS *vfs = nullptr;
	AssetDatabase *assetDb = nullptr;
	Input *input = nullptr;
	PhysicsWorld2D *physics = nullptr;
	AudioEngine *audio = nullptr;
	ParticleSystem *particles = nullptr;
	Time *time = nullptr;
	std::string pendingSceneLoad;
};

LuaContextBridge *getBridge(lua_State *L)
{
	lua_getfield(L, LUA_REGISTRYINDEX, "__verya_bridge");
	auto *bridge = static_cast<LuaContextBridge *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return bridge;
}

Entity entityFromArg(lua_State *L, int idx)
{
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, idx));
	return Entity(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
}

void parseErrorLocation(const std::string &errText, std::string &outFile, int32 &outLine)
{
	outFile = "<lua>";
	outLine = 0;
	const size_t firstColon = errText.find(':');
	if (firstColon == std::string::npos)
		return;
	// Skip Windows drive letter if e.g. C:\...
	size_t fileEnd = firstColon;
	if (firstColon == 1 && errText.size() > 2 && std::isalpha(static_cast<unsigned char>(errText[0])))
		fileEnd = errText.find(':', 2);
	if (fileEnd == std::string::npos)
		return;

	outFile = errText.substr(0, fileEnd);
	size_t pos = fileEnd + 1;
	while (pos < errText.size() && std::isdigit(static_cast<unsigned char>(errText[pos])))
	{
		outLine = outLine * 10 + (errText[pos] - '0');
		++pos;
	}
}

int tracebackErrorHandler(lua_State *L)
{
	const char *msg = lua_tostring(L, 1);
	if (!msg)
		msg = "(non-string Lua error)";
	luaL_traceback(L, L, msg, 1);
	return 1;
}

int l_vfsSearcher(lua_State *L)
{
	const char *modName = luaL_checkstring(L, 1);
	LuaContextBridge *b = getBridge(L);
	if (!b || !b->vfs)
	{
		lua_pushstring(L, "\n\t[Verya VFS] no VFS bound");
		return 1;
	}

	std::string rel = modName ? modName : "";
	std::replace(rel.begin(), rel.end(), '.', '/');

	const std::string candidates[4] = {
		VFS::normalizePath(rel + ".lua"),
		VFS::normalizePath("scripts/" + rel + ".lua"),
		VFS::normalizePath(rel + "/init.lua"),
		VFS::normalizePath("scripts/" + rel + "/init.lua")
	};

	for (const std::string &cand : candidates)
	{
		if (cand.empty())
			continue;
		std::string source;
		if (!b->vfs->readString(cand, source))
			continue;

		const std::string chunkName = "@" + cand;
		if (luaL_loadbuffer(L, source.c_str(), source.size(), chunkName.c_str()) != LUA_OK)
		{
			const char *err = lua_tostring(L, -1);
			luaL_error(L, "error loading module '%s' from VFS '%s':\n\t%s", modName, cand.c_str(), err ? err : "unknown syntax error");
			return 1;
		}
		lua_pushstring(L, cand.c_str());
		return 2;
	}

	lua_pushfstring(L, "\n\t[Verya VFS] no file '%s' or 'scripts/%s'", (rel + ".lua").c_str(), (rel + ".lua").c_str());
	return 1;
}

// ---- verya.log ----
int l_logInfo(lua_State *L)
{
	VERYA_LOG_INFO("LuaScript", luaL_optstring(L, 1, ""));
	return 0;
}
int l_logWarn(lua_State *L)
{
	VERYA_LOG_WARN("LuaScript", luaL_optstring(L, 1, ""));
	return 0;
}
int l_logError(lua_State *L)
{
	VERYA_LOG_ERROR("LuaScript", luaL_optstring(L, 1, ""));
	return 0;
}

// ---- verya.time ----
int l_timeDelta(lua_State *L)
{
	auto *b = getBridge(L);
	lua_pushnumber(L, (b && b->time) ? b->time->scaledDeltaTime() : 0.016);
	return 1;
}
int l_timeElapsed(lua_State *L)
{
	auto *b = getBridge(L);
	lua_pushnumber(L, (b && b->time) ? b->time->elapsedTime() : 0.0);
	return 1;
}

// ---- verya.i18n ----
int l_i18nGet(lua_State *L)
{
	const char *key = luaL_checkstring(L, 1);
	lua_pushstring(L, Localization::instance().get(key).c_str());
	return 1;
}
int l_i18nSetLanguage(lua_State *L)
{
	const char *code = luaL_checkstring(L, 1);
	lua_pushboolean(L, Localization::instance().setLanguageByCode(code) ? 1 : 0);
	return 1;
}
int l_i18nGetLanguage(lua_State *L)
{
	lua_pushstring(L, Localization::instance().languageCode().c_str());
	return 1;
}

// ---- verya.entity ----
int l_entityCreate(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const char *name = luaL_optstring(L, 1, "Entity");
	const Entity e = b->scene->createEntity(name);
	lua_pushinteger(L, static_cast<lua_Integer>(e.raw()));
	return 1;
}
int l_entityDestroy(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
		b->scene->destroyEntity(entityFromArg(L, 1));
	return 0;
}
int l_entityFind(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const Entity e = b->scene->findByName(luaL_checkstring(L, 1));
	lua_pushinteger(L, static_cast<lua_Integer>(e.raw()));
	return 1;
}
int l_entityFindByTag(lua_State *L)
{
	auto *b = getBridge(L);
	lua_newtable(L);
	if (!b || !b->scene)
		return 1;
	const auto ents = b->scene->findByTag(luaL_checkstring(L, 1));
	for (size_t i = 0; i < ents.size(); ++i)
	{
		lua_pushinteger(L, static_cast<lua_Integer>(ents[i].raw()));
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	return 1;
}
int l_entityInstantiatePrefab(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const std::string path = luaL_checkstring(L, 1);
	Entity spawned = INVALID_ENTITY;
	std::string text;
	if (b->vfs && b->vfs->readString(path, text))
		spawned = Prefab::instantiateFromString(*b->scene, text);
	else
		spawned = Prefab::instantiateFromFile(*b->scene, path);
	lua_pushinteger(L, static_cast<lua_Integer>(spawned.raw()));
	return 1;
}
int l_entityIsAlive(lua_State *L)
{
	auto *b = getBridge(L);
	const bool alive = b && b->scene && b->scene->registry().isAlive(entityFromArg(L, 1));
	lua_pushboolean(L, alive ? 1 : 0);
	return 1;
}
int l_entityGetName(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const auto *tag = b->scene->registry().tryGet<TagComponent>(entityFromArg(L, 1));
	lua_pushstring(L, tag ? tag->name.c_str() : "");
	return 1;
}
int l_entitySetActive(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *tag = b->scene->registry().tryGet<TagComponent>(entityFromArg(L, 1)))
			tag->active = (lua_toboolean(L, 2) != 0);
	}
	return 0;
}

// ---- verya.transform ----
int l_trGetPos(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const auto *tr = b->scene->registry().tryGet<Transform2DComponent>(entityFromArg(L, 1));
	lua_pushnumber(L, tr ? tr->position.x : 0.0);
	lua_pushnumber(L, tr ? tr->position.y : 0.0);
	return 2;
}
int l_trSetPos(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const Entity e = entityFromArg(L, 1);
	const float x = static_cast<float>(luaL_checknumber(L, 2));
	const float y = static_cast<float>(luaL_checknumber(L, 3));
	if (auto *tr = b->scene->registry().tryGet<Transform2DComponent>(e))
	{
		tr->position = Vec2(x, y);
		if (b->physics)
			b->physics->setTransform(e, tr->position, tr->rotationDeg);
	}
	return 0;
}
int l_trSetRot(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *tr = b->scene->registry().tryGet<Transform2DComponent>(entityFromArg(L, 1)))
			tr->rotationDeg = static_cast<float>(luaL_checknumber(L, 2));
	}
	return 0;
}
int l_trSetScale(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *tr = b->scene->registry().tryGet<Transform2DComponent>(entityFromArg(L, 1)))
			tr->scale = Vec2(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)));
	}
	return 0;
}
int l_trGetWorldPos(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const WorldTransform2DComponent wt = b->scene->computeWorldTransform(entityFromArg(L, 1));
	lua_pushnumber(L, wt.position.x);
	lua_pushnumber(L, wt.position.y);
	return 2;
}
int l_trGetWorldRot(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const WorldTransform2DComponent wt = b->scene->computeWorldTransform(entityFromArg(L, 1));
	lua_pushnumber(L, wt.rotationDeg);
	return 1;
}
int l_trGetWorldScale(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const WorldTransform2DComponent wt = b->scene->computeWorldTransform(entityFromArg(L, 1));
	lua_pushnumber(L, wt.scale.x);
	lua_pushnumber(L, wt.scale.y);
	return 2;
}

// ---- verya.pseudoHeight ----
int l_phGet(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->scene)
		return 0;
	const auto *ph = b->scene->registry().tryGet<PseudoHeightComponent>(entityFromArg(L, 1));
	lua_pushnumber(L, ph ? ph->zOffset : 0.0);
	lua_pushnumber(L, ph ? ph->zVelocity : 0.0);
	return 2;
}
int l_phSet(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		const Entity e = entityFromArg(L, 1);
		auto &reg = b->scene->registry();
		auto &ph = reg.has<PseudoHeightComponent>(e) ? reg.get<PseudoHeightComponent>(e) : reg.emplace<PseudoHeightComponent>(e);
		ph.zOffset = static_cast<float>(luaL_checknumber(L, 2));
		if (lua_gettop(L) >= 3)
			ph.zVelocity = static_cast<float>(luaL_checknumber(L, 3));
		ph.grounded = (ph.zOffset <= 0.0f && ph.zVelocity == 0.0f);
	}
	return 0;
}

// ---- verya.sprite & verya.animator ----
int l_spriteSetTint(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *spr = b->scene->registry().tryGet<SpriteComponent>(entityFromArg(L, 1)))
		{
			spr->tint = Color(
			    static_cast<float>(luaL_checknumber(L, 2)),
			    static_cast<float>(luaL_checknumber(L, 3)),
			    static_cast<float>(luaL_checknumber(L, 4)),
			    static_cast<float>(luaL_optnumber(L, 5, 1.0)));
		}
	}
	return 0;
}
int l_spriteSetFlip(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *spr = b->scene->registry().tryGet<SpriteComponent>(entityFromArg(L, 1)))
		{
			spr->flipX = (lua_toboolean(L, 2) != 0);
			spr->flipY = (lua_toboolean(L, 3) != 0);
		}
	}
	return 0;
}
int l_spriteSetVisible(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *spr = b->scene->registry().tryGet<SpriteComponent>(entityFromArg(L, 1)))
			spr->visible = (lua_toboolean(L, 2) != 0);
	}
	return 0;
}
int l_animPlay(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *anim = b->scene->registry().tryGet<AnimatorComponent>(entityFromArg(L, 1)))
		{
			anim->currentClip = luaL_checkstring(L, 2);
			anim->loop = (lua_gettop(L) >= 3) ? (lua_toboolean(L, 3) != 0) : true;
			anim->playing = true;
			anim->elapsed = 0.0f;
			anim->frameIndex = 0;
		}
	}
	return 0;
}

// ---- verya.camera ----
int l_camSetPos(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *tr = b->scene->registry().tryGet<Transform2DComponent>(entityFromArg(L, 1)))
			tr->position = Vec2(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)));
	}
	return 0;
}
int l_camSetZoom(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *cam = b->scene->registry().tryGet<Camera2DComponent>(entityFromArg(L, 1)))
			cam->zoom = static_cast<float>(luaL_checknumber(L, 2));
	}
	return 0;
}

// ---- verya.physics ----
int l_physSetVel(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->physics)
		b->physics->setLinearVelocity(entityFromArg(L, 1), Vec2(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3))));
	return 0;
}
int l_physGetVel(lua_State *L)
{
	auto *b = getBridge(L);
	const Vec2 v = (b && b->physics) ? b->physics->getLinearVelocity(entityFromArg(L, 1)) : Vec2(0.0f);
	lua_pushnumber(L, v.x);
	lua_pushnumber(L, v.y);
	return 2;
}
int l_physApplyForce(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->physics)
		b->physics->applyForce(entityFromArg(L, 1), Vec2(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3))));
	return 0;
}
int l_physApplyImpulse(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->physics)
		b->physics->applyImpulse(entityFromArg(L, 1), Vec2(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3))));
	return 0;
}
int l_physRaycast(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->physics)
	{
		lua_pushboolean(L, 0);
		return 1;
	}
	const RaycastHit2D hit = b->physics->raycast(
	    Vec2(static_cast<float>(luaL_checknumber(L, 1)), static_cast<float>(luaL_checknumber(L, 2))),
	    Vec2(static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4))));
	lua_pushboolean(L, hit.hit ? 1 : 0);
	lua_pushinteger(L, static_cast<lua_Integer>(hit.entity.raw()));
	lua_pushnumber(L, hit.point.x);
	lua_pushnumber(L, hit.point.y);
	return 4;
}

// ---- verya.light ----
int l_lightSetIntensity(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *l = b->scene->registry().tryGet<Light2DComponent>(entityFromArg(L, 1)))
			l->intensity = static_cast<float>(luaL_checknumber(L, 2));
	}
	return 0;
}
int l_lightSetColor(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *l = b->scene->registry().tryGet<Light2DComponent>(entityFromArg(L, 1)))
			l->color = Color(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)), 1.0f);
	}
	return 0;
}
int l_lightSetRadius(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *l = b->scene->registry().tryGet<Light2DComponent>(entityFromArg(L, 1)))
			l->radius = static_cast<float>(luaL_checknumber(L, 2));
	}
	return 0;
}
int l_lightSetEnabled(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *l = b->scene->registry().tryGet<Light2DComponent>(entityFromArg(L, 1)))
			l->enabled = (lua_toboolean(L, 2) != 0);
	}
	return 0;
}
int l_lightSetAmbient(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		b->scene->lighting().ambientColor = Color(
		    static_cast<float>(luaL_checknumber(L, 1)),
		    static_cast<float>(luaL_checknumber(L, 2)),
		    static_cast<float>(luaL_checknumber(L, 3)),
		    1.0f);
		b->scene->lighting().ambientIntensity = static_cast<float>(luaL_checknumber(L, 4));
	}
	return 0;
}
int l_lightSetCaveMode(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
		b->scene->lighting().caveMode = (lua_toboolean(L, 1) != 0);
	return 0;
}

// ---- verya.particles ----
int l_particlesBurst(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene && b->particles)
		b->particles->triggerBurst(*b->scene, entityFromArg(L, 1), static_cast<uint32>(luaL_optinteger(L, 2, 10)));
	return 0;
}
int l_particlesSetPlaying(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *p = b->scene->registry().tryGet<ParticleEmitterComponent>(entityFromArg(L, 1)))
			p->playing = (lua_toboolean(L, 2) != 0);
	}
	return 0;
}

// ---- verya.audio ----
int l_audioPlaySfx(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->audio)
		return 0;
	const std::string path = luaL_checkstring(L, 1);
	const AudioBus bus = AudioEngine::busFromName(luaL_optstring(L, 2, "SFX"));
	const float vol = static_cast<float>(luaL_optnumber(L, 3, 1.0));
	const float pitch = static_cast<float>(luaL_optnumber(L, 4, 1.0));
	const uint64 id = b->audio->playSfx(path, bus, vol, pitch);
	lua_pushinteger(L, static_cast<lua_Integer>(id));
	return 1;
}
int l_audioPlaySfx2D(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->audio)
		return 0;
	const std::string path = luaL_checkstring(L, 1);
	const float x = static_cast<float>(luaL_checknumber(L, 2));
	const float y = static_cast<float>(luaL_checknumber(L, 3));
	const float minD = static_cast<float>(luaL_optnumber(L, 4, 80.0));
	const float maxD = static_cast<float>(luaL_optnumber(L, 5, 800.0));
	const float vol = static_cast<float>(luaL_optnumber(L, 6, 1.0));
	const uint64 id = b->audio->playSfx2D(path, Vec2(x, y), minD, maxD, AudioBus::SFX, vol, 1.0f);
	lua_pushinteger(L, static_cast<lua_Integer>(id));
	return 1;
}
int l_audioPlayMusic(lua_State *L)
{
	auto *b = getBridge(L);
	if (!b || !b->audio)
		return 0;
	const bool ok = b->audio->playMusic(
	    luaL_checkstring(L, 1),
	    lua_gettop(L) >= 2 ? (lua_toboolean(L, 2) != 0) : true,
	    static_cast<float>(luaL_optnumber(L, 3, 1.0)),
	    static_cast<float>(luaL_optnumber(L, 4, 0.5)));
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}
int l_audioStopMusic(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->audio)
		b->audio->stopMusic(static_cast<float>(luaL_optnumber(L, 1, 0.5)));
	return 0;
}
int l_audioSetBusVolume(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->audio)
		b->audio->setBusVolume(AudioEngine::busFromName(luaL_checkstring(L, 1)), static_cast<float>(luaL_checknumber(L, 2)));
	return 0;
}

// ---- verya.ui ----
int l_uiSetText(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		const Entity e = entityFromArg(L, 1);
		const char *txt = luaL_checkstring(L, 2);
		if (auto *el = b->scene->registry().tryGet<UIElementComponent>(e))
			el->text = txt;
		if (auto *t2d = b->scene->registry().tryGet<Text2DComponent>(e))
			t2d->text = txt;
	}
	return 0;
}
int l_uiSetI18nKey(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *el = b->scene->registry().tryGet<UIElementComponent>(entityFromArg(L, 1)))
			el->i18nKey = luaL_checkstring(L, 2);
	}
	return 0;
}
int l_uiSetProgress(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *el = b->scene->registry().tryGet<UIElementComponent>(entityFromArg(L, 1)))
			el->progress = static_cast<float>(luaL_checknumber(L, 2));
	}
	return 0;
}
int l_uiSetVisible(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		if (auto *el = b->scene->registry().tryGet<UIElementComponent>(entityFromArg(L, 1)))
			el->visible = (lua_toboolean(L, 2) != 0);
	}
	return 0;
}

// ---- verya.input ----
int l_inputKeyDown(lua_State *L)
{
	auto *b = getBridge(L);
	const bool down = b && b->input && b->input->isKeyDown(Input::keyFromName(luaL_checkstring(L, 1)));
	lua_pushboolean(L, down ? 1 : 0);
	return 1;
}
int l_inputKeyPressed(lua_State *L)
{
	auto *b = getBridge(L);
	const bool pressed = b && b->input && b->input->isKeyPressed(Input::keyFromName(luaL_checkstring(L, 1)));
	lua_pushboolean(L, pressed ? 1 : 0);
	return 1;
}
int l_inputMousePos(lua_State *L)
{
	auto *b = getBridge(L);
	const Vec2 mp = (b && b->input) ? b->input->mousePosition() : Vec2(0.0f);
	lua_pushnumber(L, mp.x);
	lua_pushnumber(L, mp.y);
	return 2;
}

// ---- verya.postfx ----
int l_postfxSetVignette(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		auto &pp = b->scene->postProcess();
		pp.vignetteIntensity = static_cast<float>(luaL_checknumber(L, 1));
		if (lua_gettop(L) >= 4)
		{
			pp.vignetteColor = Color(
			    static_cast<float>(luaL_checknumber(L, 2)),
			    static_cast<float>(luaL_checknumber(L, 3)),
			    static_cast<float>(luaL_checknumber(L, 4)),
			    1.0f);
		}
	}
	return 0;
}
int l_postfxShake(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		auto &pp = b->scene->postProcess();
		pp.shakeTrauma = std::clamp(pp.shakeTrauma + static_cast<float>(luaL_checknumber(L, 1)), 0.0f, 1.0f);
	}
	return 0;
}
int l_postfxColorGrade(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		auto &pp = b->scene->postProcess();
		pp.exposure = static_cast<float>(luaL_checknumber(L, 1));
		pp.contrast = static_cast<float>(luaL_checknumber(L, 2));
		pp.saturation = static_cast<float>(luaL_checknumber(L, 3));
		pp.temperature = static_cast<float>(luaL_optnumber(L, 4, 0.0));
	}
	return 0;
}
int l_postfxSetFilter(lua_State *L)
{
	auto *b = getBridge(L);
	if (b && b->scene)
	{
		const std::string mode = luaL_checkstring(L, 1);
		auto &pp = b->scene->postProcess();
		if (mode == "glitch")
			pp.filter = FullscreenFilter::GLITCH;
		else if (mode == "underwater")
			pp.filter = FullscreenFilter::UNDERWATER;
		else
			pp.filter = FullscreenFilter::NONE;
		pp.filterIntensity = static_cast<float>(luaL_optnumber(L, 2, 0.5));
	}
	return 0;
}

// ---- verya.scene ----
int l_sceneGetName(lua_State *L)
{
	auto *b = getBridge(L);
	lua_pushstring(L, (b && b->scene) ? b->scene->name().c_str() : "");
	return 1;
}
int l_sceneEntityCount(lua_State *L)
{
	auto *b = getBridge(L);
	lua_pushinteger(L, (b && b->scene) ? static_cast<lua_Integer>(b->scene->registry().aliveCount()) : 0);
	return 1;
}
int l_sceneLoad(lua_State *L)
{
	auto *b = getBridge(L);
	if (b)
		b->pendingSceneLoad = luaL_checkstring(L, 1);
	return 0;
}

void registerModuleTable(lua_State *L, const char *name, const luaL_Reg *funcs)
{
	lua_newtable(L);
	luaL_setfuncs(L, funcs, 0);
	lua_setfield(L, -2, name);
}

}

struct LuaEngine::Impl
{
	lua_State *L = nullptr;
	LuaContextBridge bridge;
	std::unordered_map<uint64, ScriptInstance> instances;
	std::vector<Entity> aliveScratch;
	std::vector<Entity> uiAliveScratch;

	void recordError(Entity entity, const std::string &scriptPath, const std::string &rawErr, std::vector<LuaErrorRecord> &errors)
	{
		LuaErrorRecord rec;
		rec.entity = entity;
		rec.scriptPath = scriptPath;
		rec.message = rawErr;
		parseErrorLocation(rawErr, rec.scriptPath, rec.line);
		if (rec.scriptPath == "<lua>" && !scriptPath.empty())
			rec.scriptPath = scriptPath;

		VERYA_LOG_ERROR("Lua", rec.scriptPath, ":", rec.line, " -> ", rec.message);
		errors.push_back(std::move(rec));
	}

	bool callInstanceHook(Entity entity, ScriptInstance &inst, const char *hookName, int numArgs, std::vector<LuaErrorRecord> &errors)
	{
		if (inst.errored || inst.envRef == LUA_NOREF)
		{
			if (numArgs > 0)
				lua_pop(L, numArgs);
			return false;
		}

		lua_rawgeti(L, LUA_REGISTRYINDEX, inst.envRef);
		lua_getfield(L, -1, hookName);
		if (!lua_isfunction(L, -1))
		{
			lua_pop(L, 2 + numArgs);
			return true;
		}

		// Reorder stack: [args...] [env] [fn] -> [errHandler] [fn] [args...]
		lua_remove(L, -2); // remove env -> [args...] [fn]
		const int fnIdx = lua_gettop(L);
		if (numArgs > 0)
			lua_insert(L, fnIdx - numArgs); // [fn] [args...]

		lua_pushcfunction(L, tracebackErrorHandler);
		const int baseIdx = lua_gettop(L) - numArgs - 1;
		lua_insert(L, baseIdx); // [errHandler] [fn] [args...]

		if (lua_pcall(L, numArgs, 0, baseIdx) != LUA_OK)
		{
			const char *errMsg = lua_tostring(L, -1);
			inst.errored = true;
			recordError(entity, inst.scriptPath, errMsg ? errMsg : "Lua runtime error", errors);
			lua_pop(L, 2); // error + errHandler
			return false;
		}

		lua_remove(L, baseIdx); // remove errHandler
		return true;
	}
};

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

LuaEngine::LuaEngine()
    : impl_(std::make_unique<Impl>())
{
	impl_->bridge.engine = this;
}

LuaEngine::~LuaEngine()
{
	shutdown();
}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool LuaEngine::initialize()
{
	shutdown();
	impl_->L = luaL_newstate();
	if (!impl_->L)
		return false;

	luaL_openlibs(impl_->L);
	lua_pushlightuserdata(impl_->L, &impl_->bridge);
	lua_setfield(impl_->L, LUA_REGISTRYINDEX, "__verya_bridge");

	// Register VFS module searcher at package.searchers[2] (right after package.preload)
	lua_getglobal(impl_->L, "package");
	lua_getfield(impl_->L, -1, "searchers");
	if (lua_istable(impl_->L, -1))
	{
		const lua_Integer n = static_cast<lua_Integer>(luaL_len(impl_->L, -1));
		for (lua_Integer i = n; i >= 2; --i)
		{
			lua_geti(impl_->L, -1, i);
			lua_seti(impl_->L, -2, i + 1);
		}
		lua_pushcfunction(impl_->L, l_vfsSearcher);
		lua_seti(impl_->L, -2, 2);
	}
	lua_pop(impl_->L, 2);

	lua_newtable(impl_->L);

	static const luaL_Reg logFuncs[] = {
		{ "info",  l_logInfo  },
		{ "warn",  l_logWarn  },
		{ "error", l_logError },
		{ nullptr, nullptr    }
	};
	static const luaL_Reg timeFuncs[] = {
		{ "deltaTime", l_timeDelta   },
		{ "elapsed",   l_timeElapsed },
		{ nullptr,     nullptr       }
	};
	static const luaL_Reg i18nFuncs[] = {
		{ "get",         l_i18nGet         },
		{ "setLanguage", l_i18nSetLanguage },
		{ "getLanguage", l_i18nGetLanguage },
		{ nullptr,       nullptr           }
	};
	static const luaL_Reg entityFuncs[] = {
		{ "create",            l_entityCreate            },
		{ "destroy",           l_entityDestroy           },
		{ "find",              l_entityFind              },
		{ "findByTag",         l_entityFindByTag         },
		{ "instantiatePrefab", l_entityInstantiatePrefab },
		{ "isAlive",           l_entityIsAlive           },
		{ "getName",           l_entityGetName           },
		{ "setActive",         l_entitySetActive         },
		{ nullptr,             nullptr                   }
	};
	static const luaL_Reg trFuncs[] = {
		{ "getPosition",      l_trGetPos        },
		{ "setPosition",      l_trSetPos        },
		{ "setRotation",      l_trSetRot        },
		{ "setScale",         l_trSetScale      },
		{ "getWorldPosition", l_trGetWorldPos   },
		{ "getWorldRotation", l_trGetWorldRot   },
		{ "getWorldScale",    l_trGetWorldScale },
		{ nullptr,            nullptr           }
	};
	static const luaL_Reg phFuncs[] = {
		{ "get",   l_phGet },
		{ "set",   l_phSet },
		{ nullptr, nullptr }
	};
	static const luaL_Reg sprFuncs[] = {
		{ "setTint",    l_spriteSetTint    },
		{ "setFlip",    l_spriteSetFlip    },
		{ "setVisible", l_spriteSetVisible },
		{ nullptr,      nullptr            }
	};
	static const luaL_Reg animFuncs[] = {
		{ "play",  l_animPlay },
		{ nullptr, nullptr    }
	};
	static const luaL_Reg camFuncs[] = {
		{ "setPosition", l_camSetPos  },
		{ "setZoom",     l_camSetZoom },
		{ nullptr,       nullptr      }
	};
	static const luaL_Reg physFuncs[] = {
		{ "setVelocity",  l_physSetVel       },
		{ "getVelocity",  l_physGetVel       },
		{ "applyForce",   l_physApplyForce   },
		{ "applyImpulse", l_physApplyImpulse },
		{ "raycast",      l_physRaycast      },
		{ nullptr,        nullptr            }
	};
	static const luaL_Reg lightFuncs[] = {
		{ "setIntensity", l_lightSetIntensity },
		{ "setColor",     l_lightSetColor     },
		{ "setRadius",    l_lightSetRadius    },
		{ "setEnabled",   l_lightSetEnabled   },
		{ "setAmbient",   l_lightSetAmbient   },
		{ "setCaveMode",  l_lightSetCaveMode  },
		{ nullptr,        nullptr             }
	};
	static const luaL_Reg partFuncs[] = {
		{ "burst",      l_particlesBurst      },
		{ "setPlaying", l_particlesSetPlaying },
		{ nullptr,      nullptr               }
	};
	static const luaL_Reg audFuncs[] = {
		{ "playSfx",      l_audioPlaySfx      },
		{ "playSfx2D",    l_audioPlaySfx2D    },
		{ "playMusic",    l_audioPlayMusic    },
		{ "stopMusic",    l_audioStopMusic    },
		{ "setBusVolume", l_audioSetBusVolume },
		{ nullptr,        nullptr             }
	};
	static const luaL_Reg uiFuncs[] = {
		{ "setText",     l_uiSetText     },
		{ "setI18nKey",  l_uiSetI18nKey  },
		{ "setProgress", l_uiSetProgress },
		{ "setVisible",  l_uiSetVisible  },
		{ nullptr,       nullptr         }
	};
	static const luaL_Reg inpFuncs[] = {
		{ "isKeyDown",    l_inputKeyDown    },
		{ "isKeyPressed", l_inputKeyPressed },
		{ "getMousePos",  l_inputMousePos   },
		{ nullptr,        nullptr           }
	};
	static const luaL_Reg ppFuncs[] = {
		{ "setVignette",    l_postfxSetVignette },
		{ "addScreenShake", l_postfxShake       },
		{ "setColorGrade",  l_postfxColorGrade  },
		{ "setFilter",      l_postfxSetFilter   },
		{ nullptr,          nullptr             }
	};
	static const luaL_Reg scnFuncs[] = {
		{ "getName",     l_sceneGetName     },
		{ "entityCount", l_sceneEntityCount },
		{ "load",        l_sceneLoad        },
		{ nullptr,       nullptr            }
	};

	registerModuleTable(impl_->L, "log", logFuncs);
	registerModuleTable(impl_->L, "time", timeFuncs);
	registerModuleTable(impl_->L, "i18n", i18nFuncs);
	registerModuleTable(impl_->L, "entity", entityFuncs);
	registerModuleTable(impl_->L, "transform", trFuncs);
	registerModuleTable(impl_->L, "pseudoHeight", phFuncs);
	registerModuleTable(impl_->L, "sprite", sprFuncs);
	registerModuleTable(impl_->L, "animator", animFuncs);
	registerModuleTable(impl_->L, "camera", camFuncs);
	registerModuleTable(impl_->L, "physics", physFuncs);
	registerModuleTable(impl_->L, "light", lightFuncs);
	registerModuleTable(impl_->L, "particles", partFuncs);
	registerModuleTable(impl_->L, "audio", audFuncs);
	registerModuleTable(impl_->L, "ui", uiFuncs);
	registerModuleTable(impl_->L, "input", inpFuncs);
	registerModuleTable(impl_->L, "postfx", ppFuncs);
	registerModuleTable(impl_->L, "scene", scnFuncs);

	lua_setglobal(impl_->L, "verya");
	return true;
}

void LuaEngine::shutdown()
{
	if (!impl_)
		return;
	if (impl_->L)
	{
		for (auto &kv : impl_->instances)
		{
			if (kv.second.initialized && !kv.second.errored && kv.second.envRef != LUA_NOREF)
			{
				const Entity e(static_cast<uint32>(kv.first & 0xFFFFFFFFU), static_cast<uint32>(kv.first >> 32));
				impl_->callInstanceHook(e, kv.second, "onDestroy", 0, errors_);
			}
			if (kv.second.envRef != LUA_NOREF)
				luaL_unref(impl_->L, LUA_REGISTRYINDEX, kv.second.envRef);
		}
		impl_->instances.clear();
		lua_close(impl_->L);
		impl_->L = nullptr;
	}
}

void LuaEngine::bindSubsystems(
    Scene *scene,
    VFS *vfs,
    AssetDatabase *assetDb,
    Input *input,
    PhysicsWorld2D *physics,
    AudioEngine *audio,
    ParticleSystem *particles,
    Time *time)
{
	impl_->bridge.scene = scene;
	impl_->bridge.vfs = vfs;
	impl_->bridge.assetDb = assetDb;
	impl_->bridge.input = input;
	impl_->bridge.physics = physics;
	impl_->bridge.audio = audio;
	impl_->bridge.particles = particles;
	impl_->bridge.time = time;
}

bool LuaEngine::executeString(const std::string &code, const std::string &chunkName)
{
	if (!impl_->L)
		return false;

	lua_pushcfunction(impl_->L, tracebackErrorHandler);
	const int errIdx = lua_gettop(impl_->L);
	const std::string name = "@" + chunkName;

	if (luaL_loadbuffer(impl_->L, code.c_str(), code.size(), name.c_str()) != LUA_OK)
	{
		const char *err = lua_tostring(impl_->L, -1);
		impl_->recordError(INVALID_ENTITY, chunkName, err ? err : "Lua syntax error", errors_);
		lua_pop(impl_->L, 2);
		return false;
	}

	if (lua_pcall(impl_->L, 0, 0, errIdx) != LUA_OK)
	{
		const char *err = lua_tostring(impl_->L, -1);
		impl_->recordError(INVALID_ENTITY, chunkName, err ? err : "Lua runtime error", errors_);
		lua_pop(impl_->L, 2);
		return false;
	}

	lua_pop(impl_->L, 1);
	return true;
}

void LuaEngine::startSceneScripts()
{
	if (!impl_->L || !impl_->bridge.scene)
		return;

	Scene *scene = impl_->bridge.scene;
	std::vector<Entity> scriptEntities;
	scene->registry().each<ScriptComponent>([&](Entity e, const ScriptComponent &sc) {
		if (sc.enabled)
			scriptEntities.push_back(e);
	});

	for (Entity e : scriptEntities)
	{
		if (!scene->registry().isAlive(e))
			continue;
		const auto *sc = scene->registry().tryGet<ScriptComponent>(e);
		if (!sc)
			continue;

		auto &inst = impl_->instances[e.raw()];
		if (inst.initialized || inst.errored)
			continue;

		std::string vpath = sc->script.pathHint;
		if (impl_->bridge.assetDb)
			vpath = impl_->bridge.assetDb->resolvePath(sc->script);
		inst.scriptPath = vpath;

		std::string code;
		bool loadedBytes = false;
		if (impl_->bridge.vfs && !vpath.empty())
			loadedBytes = impl_->bridge.vfs->readString(vpath, code);

		if (!loadedBytes)
		{
			inst.errored = true;
			impl_->recordError(e, vpath, vpath + ":0: Failed to read Lua script", errors_);
			continue;
		}

		// Create isolated per-entity environment inheriting _G
		lua_newtable(impl_->L);
		lua_pushinteger(impl_->L, static_cast<lua_Integer>(e.raw()));
		lua_setfield(impl_->L, -2, "SELF_ENTITY");
		lua_newtable(impl_->L);
		lua_getglobal(impl_->L, "_G");
		lua_setfield(impl_->L, -2, "__index");
		lua_setmetatable(impl_->L, -2);
		inst.envRef = luaL_ref(impl_->L, LUA_REGISTRYINDEX);

		const std::string chunkName = "@" + vpath;
		if (luaL_loadbuffer(impl_->L, code.c_str(), code.size(), chunkName.c_str()) != LUA_OK)
		{
			const char *err = lua_tostring(impl_->L, -1);
			inst.errored = true;
			impl_->recordError(e, vpath, err ? err : "Lua syntax error", errors_);
			lua_pop(impl_->L, 1);
			continue;
		}

		lua_rawgeti(impl_->L, LUA_REGISTRYINDEX, inst.envRef);
		lua_setupvalue(impl_->L, -2, 1); // set _ENV

		lua_pushcfunction(impl_->L, tracebackErrorHandler);
		lua_insert(impl_->L, -2); // [errHandler] [chunk]
		const int errIdx = lua_gettop(impl_->L) - 1;

		if (lua_pcall(impl_->L, 0, 0, errIdx) != LUA_OK)
		{
			const char *err = lua_tostring(impl_->L, -1);
			inst.errored = true;
			impl_->recordError(e, vpath, err ? err : "Lua runtime error", errors_);
			lua_pop(impl_->L, 2);
			continue;
		}
		lua_pop(impl_->L, 1); // errHandler

		inst.initialized = true;
		impl_->callInstanceHook(e, inst, "onCreate", 0, errors_);
	}
}

void LuaEngine::update(float dt)
{
	if (!impl_->L || !impl_->bridge.scene)
		return;

	startSceneScripts();

	for (auto it = impl_->instances.begin(); it != impl_->instances.end();)
	{
		const uint64 raw = it->first;
		const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
		if (!impl_->bridge.scene->registry().isAlive(e) || !impl_->bridge.scene->registry().has<ScriptComponent>(e))
		{
			if (it->second.initialized && !it->second.errored)
				impl_->callInstanceHook(e, it->second, "onDestroy", 0, errors_);
			if (it->second.envRef != LUA_NOREF)
				luaL_unref(impl_->L, LUA_REGISTRYINDEX, it->second.envRef);
			it = impl_->instances.erase(it);
		}
		else
		{
			++it;
		}
	}

	impl_->aliveScratch.clear();
	impl_->bridge.scene->registry().each<ScriptComponent>([&](Entity e, const ScriptComponent &sc) {
		if (sc.enabled)
			impl_->aliveScratch.push_back(e);
	});

	for (Entity e : impl_->aliveScratch)
	{
		if (!impl_->bridge.scene->registry().isAlive(e))
			continue;
		auto it = impl_->instances.find(e.raw());
		if (it == impl_->instances.end() || !it->second.initialized || it->second.errored)
			continue;

		lua_pushnumber(impl_->L, dt);
		impl_->callInstanceHook(e, it->second, "onUpdate", 1, errors_);
	}
}

void LuaEngine::fixedUpdate(float fixedDt)
{
	if (!impl_->L || !impl_->bridge.scene)
		return;

	impl_->aliveScratch.clear();
	impl_->bridge.scene->registry().each<ScriptComponent>([&](Entity e, const ScriptComponent &sc) {
		if (sc.enabled)
			impl_->aliveScratch.push_back(e);
	});

	for (Entity e : impl_->aliveScratch)
	{
		if (!impl_->bridge.scene->registry().isAlive(e))
			continue;
		auto it = impl_->instances.find(e.raw());
		if (it == impl_->instances.end() || !it->second.initialized || it->second.errored)
			continue;

		lua_pushnumber(impl_->L, fixedDt);
		impl_->callInstanceHook(e, it->second, "onFixedUpdate", 1, errors_);
	}
}

void LuaEngine::dispatchCollision(Entity entity, Entity other, bool isSensor, bool began)
{
	if (!impl_->L || !impl_->bridge.scene || !impl_->bridge.scene->registry().isAlive(entity))
		return;
	auto it = impl_->instances.find(entity.raw());
	if (it == impl_->instances.end() || !it->second.initialized || it->second.errored)
		return;

	const char *hook = nullptr;
	if (isSensor)
		hook = began ? "onTriggerEnter" : "onTriggerExit";
	else
		hook = began ? "onCollisionEnter" : "onCollisionExit";

	lua_pushinteger(impl_->L, static_cast<lua_Integer>(other.raw()));
	impl_->callInstanceHook(entity, it->second, hook, 1, errors_);
}

void LuaEngine::dispatchAnimationEvent(Entity entity, const std::string &eventName, const std::string &payload)
{
	if (!impl_->L)
		return;
	auto it = impl_->instances.find(entity.raw());
	if (it == impl_->instances.end() || !it->second.initialized || it->second.errored)
		return;

	lua_pushstring(impl_->L, eventName.c_str());
	lua_pushstring(impl_->L, payload.c_str());
	impl_->callInstanceHook(entity, it->second, "onAnimationEvent", 2, errors_);
}

void LuaEngine::dispatchUIEvent(const UIEvent &ev)
{
	if (!impl_->L || !impl_->bridge.scene)
		return;

	impl_->uiAliveScratch.clear();
	impl_->bridge.scene->registry().each<ScriptComponent>([&](Entity e, const ScriptComponent &sc) {
		if (sc.enabled)
			impl_->uiAliveScratch.push_back(e);
	});

	for (Entity e : impl_->uiAliveScratch)
	{
		auto it = impl_->instances.find(e.raw());
		if (it == impl_->instances.end() || !it->second.initialized || it->second.errored)
			continue;

		lua_pushstring(impl_->L, ev.elementName.c_str());
		lua_pushstring(impl_->L, ev.action.c_str());
		lua_pushstring(impl_->L, ev.eventType.c_str());
		impl_->callInstanceHook(e, it->second, "onUIEvent", 3, errors_);
	}
}

void LuaEngine::reloadScript(const std::string &virtualPath)
{
	const std::string norm = VFS::normalizePath(virtualPath);
	for (auto &kv : impl_->instances)
	{
		if (VFS::normalizePath(kv.second.scriptPath) == norm)
		{
			if (kv.second.envRef != LUA_NOREF)
			{
				luaL_unref(impl_->L, LUA_REGISTRYINDEX, kv.second.envRef);
				kv.second.envRef = LUA_NOREF;
			}
			kv.second.initialized = false;
			kv.second.errored = false;
		}
	}
}

bool LuaEngine::isInstanceErrored(Entity entity) const
{
	auto it = impl_->instances.find(entity.raw());
	return (it != impl_->instances.end()) ? it->second.errored : false;
}

lua_State *LuaEngine::state() const
{
	return impl_->L;
}

}
