#include <verya/editor/EditorLuaAPI.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/SceneSerializer.h>
#include <stb_image_write.h>

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace verya {

namespace {

EditorSession *getSession(lua_State *L)
{
	lua_getfield(L, LUA_REGISTRYINDEX, "__verya_editor_session");
	auto *s = static_cast<EditorSession *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return s;
}

int ed_projectNew(lua_State *L)
{
	auto *s = getSession(L);
	const char *dir = luaL_checkstring(L, 1);
	const char *name = luaL_optstring(L, 2, "VeryaProject");
	lua_pushboolean(L, (s && s->createProject(dir, name)) ? 1 : 0);
	return 1;
}

int ed_projectOpen(lua_State *L)
{
	auto *s = getSession(L);
	const char *dir = luaL_checkstring(L, 1);
	lua_pushboolean(L, (s && s->openProject(dir)) ? 1 : 0);
	return 1;
}

int ed_projectDir(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushstring(L, s ? s->projectDir().c_str() : "");
	return 1;
}

int ed_assetScan(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushinteger(L, s ? static_cast<lua_Integer>(s->scanAssets()) : 0);
	return 1;
}

int ed_assetUuid(lua_State *L)
{
	auto *s = getSession(L);
	const char *vpath = luaL_checkstring(L, 1);
	const UUID id = s ? s->assetDb().findUuidByPath(vpath) : UUID::null();
	lua_pushstring(L, id.isValid() ? id.toString().c_str() : "");
	return 1;
}

int ed_assetImport(lua_State *L)
{
	auto *s = getSession(L);
	const char *src = luaL_checkstring(L, 1);
	const char *subdir = luaL_optstring(L, 2, "");
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No editor session");
		return 2;
	}
	const AssetImportResult r = s->importAsset(src, subdir);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.virtualPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_assetRename(lua_State *L)
{
	auto *s = getSession(L);
	const char *oldPath = luaL_checkstring(L, 1);
	const char *newName = luaL_checkstring(L, 2);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No editor session");
		return 2;
	}
	const AssetRenameResult r = s->renameAsset(oldPath, newName);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.newVirtualPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_sceneRename(lua_State *L)
{
	auto *s = getSession(L);
	const char *name = luaL_checkstring(L, 1);
	lua_pushboolean(L, (s && s->renameScene(name)) ? 1 : 0);
	return 1;
}

int ed_isDirty(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushboolean(L, (s && s->hasUnsavedChanges()) ? 1 : 0);
	return 1;
}

int ed_projectClose(lua_State *L)
{
	if (auto *s = getSession(L))
		s->closeProject();
	return 0;
}

int ed_projectDelete(lua_State *L)
{
	auto *s = getSession(L);
	const char *dir = luaL_checkstring(L, 1);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const ProjectDeleteResult r = s->deleteProject(dir);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.errorMessage.c_str());
	return 2;
}

int ed_sceneNew(lua_State *L)
{
	auto *s = getSession(L);
	if (s)
		s->newScene(luaL_optstring(L, 1, "MainScene"));
	return 0;
}

int ed_sceneLoad(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushboolean(L, (s && s->loadScene(luaL_checkstring(L, 1))) ? 1 : 0);
	return 1;
}

int ed_sceneSave(lua_State *L)
{
	auto *s = getSession(L);
	const char *p = luaL_optstring(L, 1, "");
	lua_pushboolean(L, (s && s->saveScene(p)) ? 1 : 0);
	return 1;
}

int ed_entityCreate(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const char *name = luaL_optstring(L, 1, "Entity");
	Entity parent = INVALID_ENTITY;
	if (lua_gettop(L) >= 2 && lua_isinteger(L, 2))
	{
		const uint64 raw = static_cast<uint64>(lua_tointeger(L, 2));
		parent = Entity(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	}
	const Entity created = s->createEntity(name, parent);
	lua_pushinteger(L, static_cast<lua_Integer>(created.raw()));
	return 1;
}

int ed_entityDelete(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	lua_pushboolean(L, (s && s->deleteEntity(e)) ? 1 : 0);
	return 1;
}

int ed_entityFind(lua_State *L)
{
	auto *s = getSession(L);
	const Entity e = s ? s->scene().findByName(luaL_checkstring(L, 1)) : INVALID_ENTITY;
	lua_pushinteger(L, static_cast<lua_Integer>(e.raw()));
	return 1;
}

int ed_entitySetActive(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	const bool active = lua_toboolean(L, 2) != 0;
	lua_pushboolean(L, (s && s->setEntityActive(e, active)) ? 1 : 0);
	return 1;
}

int ed_entityChangeType(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	const char *preset = luaL_checkstring(L, 2);
	lua_pushboolean(L, (s && s->changeEntityType(e, preset)) ? 1 : 0);
	return 1;
}

int ed_entityCopy(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	const std::string snap = s ? s->serializeEntityClipboard(e) : std::string();
	lua_pushstring(L, snap.c_str());
	return 1;
}

int ed_entityPaste(lua_State *L)
{
	auto *s = getSession(L);
	const char *snap = luaL_checkstring(L, 1);
	const float ox = static_cast<float>(luaL_optnumber(L, 2, 24.0));
	const float oy = static_cast<float>(luaL_optnumber(L, 3, 24.0));
	const Entity created = s ? s->pasteEntityClipboard(snap, INVALID_ENTITY, Vec2(ox, oy)) : INVALID_ENTITY;
	lua_pushinteger(L, static_cast<lua_Integer>(created.raw()));
	return 1;
}

int ed_componentSet(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	const char *typeName = luaL_checkstring(L, 2);
	const char *jsonStr = luaL_checkstring(L, 3);
	bool ok = false;
	try
	{
		const nlohmann::json j = nlohmann::json::parse(jsonStr);
		ok = s->setComponent(e, typeName, j);
	}
	catch (const std::exception &ex)
	{
		VERYA_LOG_ERROR("EditorLua", "componentSet JSON error: ", ex.what());
	}
	lua_pushboolean(L, ok ? 1 : 0);
	return 1;
}

int ed_componentRemove(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	lua_pushboolean(L, (s && s->removeComponent(e, luaL_checkstring(L, 2))) ? 1 : 0);
	return 1;
}

int ed_prefabSave(lua_State *L)
{
	auto *s = getSession(L);
	const uint64 raw = static_cast<uint64>(luaL_checkinteger(L, 1));
	const Entity e(static_cast<uint32>(raw & 0xFFFFFFFFU), static_cast<uint32>(raw >> 32));
	lua_pushboolean(L, (s && s->savePrefab(e, luaL_checkstring(L, 2))) ? 1 : 0);
	return 1;
}

int ed_prefabInstantiate(lua_State *L)
{
	auto *s = getSession(L);
	const Entity e = s ? s->instantiatePrefab(luaL_checkstring(L, 1)) : INVALID_ENTITY;
	lua_pushinteger(L, static_cast<lua_Integer>(e.raw()));
	return 1;
}

int ed_setLighting(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	LightingEnvironment env = s->scene().lighting();
	env.ambientColor = Color(
	    static_cast<float>(luaL_checknumber(L, 1)),
	    static_cast<float>(luaL_checknumber(L, 2)),
	    static_cast<float>(luaL_checknumber(L, 3)),
	    1.0f);
	env.ambientIntensity = static_cast<float>(luaL_optnumber(L, 4, 1.0));
	if (lua_gettop(L) >= 5)
		env.caveMode = (lua_toboolean(L, 5) != 0);
	lua_pushboolean(L, s->setLighting(env) ? 1 : 0);
	return 1;
}

int ed_setPostProcess(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	PostProcessSettings pp = s->scene().postProcess();
	pp.vignetteIntensity = static_cast<float>(luaL_optnumber(L, 1, pp.vignetteIntensity));
	pp.exposure = static_cast<float>(luaL_optnumber(L, 2, pp.exposure));
	pp.contrast = static_cast<float>(luaL_optnumber(L, 3, pp.contrast));
	pp.saturation = static_cast<float>(luaL_optnumber(L, 4, pp.saturation));
	lua_pushboolean(L, s->setPostProcess(pp) ? 1 : 0);
	return 1;
}

int ed_undo(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushboolean(L, (s && s->undo()) ? 1 : 0);
	return 1;
}

int ed_redo(lua_State *L)
{
	auto *s = getSession(L);
	lua_pushboolean(L, (s && s->redo()) ? 1 : 0);
	return 1;
}

int ed_setLanguage(lua_State *L)
{
	lua_pushboolean(L, Localization::instance().setLanguageByCode(luaL_checkstring(L, 1)) ? 1 : 0);
	return 1;
}

int ed_writeTextFile(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const std::string path = s->resolveProjectPath(luaL_checkstring(L, 1));
	size_t len = 0;
	const char *content = luaL_checklstring(L, 2, &len);

	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(path).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	std::ofstream out(path, std::ios::out | std::ios::binary);
	if (out.is_open())
		out.write(content, static_cast<std::streamsize>(len));
	lua_pushboolean(L, out.good() ? 1 : 0);
	return 1;
}

int ed_generatePng(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const std::string path = s->resolveProjectPath(luaL_checkstring(L, 1));
	const int w = static_cast<int>(luaL_checkinteger(L, 2));
	const int h = static_cast<int>(luaL_checkinteger(L, 3));
	const uint8 r = static_cast<uint8>(luaL_checkinteger(L, 4));
	const uint8 g = static_cast<uint8>(luaL_checkinteger(L, 5));
	const uint8 b = static_cast<uint8>(luaL_checkinteger(L, 6));
	const uint8 a = static_cast<uint8>(luaL_optinteger(L, 7, 255));
	const std::string pattern = luaL_optstring(L, 8, "solid");

	std::vector<uint8> pixels(static_cast<size_t>(w) * h * 4, 0);
	auto setPx = [&](int px, int py, uint8 cr, uint8 cg, uint8 cb, uint8 ca) {
		if (px < 0 || py < 0 || px >= w || py >= h)
			return;
		const size_t i = (static_cast<size_t>(py) * w + px) * 4;
		pixels[i + 0] = cr;
		pixels[i + 1] = cg;
		pixels[i + 2] = cb;
		pixels[i + 3] = ca;
	};

	if (pattern == "grass_tiles")
	{
		// Rich lush 2-tile meadow grass tileset (left tile: grass blades, right tile: clover + wildflowers)
		const int halfW = std::max(1, w / 2);
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const int tileIdx = (x >= halfW) ? 1 : 0;
				const int lx = x % halfW;
				const uint32 hash = static_cast<uint32>((x * 73856093) ^ (y * 19349663));
				const float patch = std::sin(static_cast<float>(x) * 0.14f) * std::cos(static_cast<float>(y) * 0.14f);
				int pr = static_cast<int>(r) + static_cast<int>(patch * 10.0f) + static_cast<int>(hash % 9) - 4;
				int pg = static_cast<int>(g) + static_cast<int>(patch * 14.0f) + static_cast<int>((hash >> 3) % 11) - 5;
				int pb = static_cast<int>(b) + static_cast<int>(patch * 6.0f);
				// Soft tile grass blade tufts
				if ((hash % 47) == 0)
				{
					pr -= 14;
					pg += 16;
					pb -= 8;
				}
				else if (tileIdx == 1 && ((lx == 18 && y == 20) || (lx == 44 && y == 42) || (lx == 30 && y == 14)))
				{
					// Tiny warm meadow wildflowers on variant tile 2
					pr = 242;
					pg = 224;
					pb = 115;
				}
				setPx(x, y, static_cast<uint8>(std::clamp(pr, 0, 255)), static_cast<uint8>(std::clamp(pg, 0, 255)), static_cast<uint8>(std::clamp(pb, 0, 255)), 255);
			}
		}
	}
	else if (pattern == "pine_tree")
	{
		// Stylized layered evergreen pine with bark trunk & 3 shaded foliage tiers + crisp outline
		const float cx = w * 0.5f;
		const int trunkTop = static_cast<int>(h * 0.72f);
		const int trunkHalfW = std::max(3, w / 12);
		for (int y = trunkTop; y < h - 2; ++y)
		{
			for (int x = static_cast<int>(cx) - trunkHalfW; x <= static_cast<int>(cx) + trunkHalfW; ++x)
			{
				const bool edge = (x == static_cast<int>(cx) - trunkHalfW || x == static_cast<int>(cx) + trunkHalfW || y == h - 3);
				if (edge)
					setPx(x, y, 42, 26, 16, 255);
				else
					setPx(x, y, (x < cx) ? 105 : 82, (x < cx) ? 68 : 50, (x < cx) ? 42 : 30, 255);
			}
		}
		auto drawTier = [&](float topY, float botY, float halfSpan, int shadeShift) {
			for (int y = static_cast<int>(topY); y <= static_cast<int>(botY); ++y)
			{
				const float t = (y - topY) / std::max(1.0f, botY - topY);
				const float hw = std::max(1.0f, t * halfSpan);
				for (int x = static_cast<int>(cx - hw); x <= static_cast<int>(cx + hw); ++x)
				{
					const float distEdge = hw - std::abs(x - cx);
					if (distEdge < 1.2f || y == static_cast<int>(botY))
						setPx(x, y, 18, 44, 24, 255);
					else
					{
						const int highlight = (x < cx - hw * 0.15f) ? 18 : ((x > cx + hw * 0.2f) ? -14 : 0);
						setPx(x, y, static_cast<uint8>(std::clamp(38 + shadeShift + highlight, 0, 255)),
						      static_cast<uint8>(std::clamp(108 + shadeShift + highlight, 0, 255)),
						      static_cast<uint8>(std::clamp(52 + shadeShift / 2 + highlight, 0, 255)), 255);
					}
				}
			}
		};
		drawTier(h * 0.40f, h * 0.78f, w * 0.44f, -8);
		drawTier(h * 0.22f, h * 0.56f, w * 0.36f, 6);
		drawTier(h * 0.06f, h * 0.36f, w * 0.26f, 20);
	}
	else if (pattern == "survivor")
	{
		// Stylized Don't-Starve-inspired explorer character with head, eyes, scarf & wool coat
		const float cx = w * 0.5f;
		// Coat torso
		for (int y = static_cast<int>(h * 0.45f); y < static_cast<int>(h * 0.84f); ++y)
		{
			const float hw = w * 0.24f + ((y - h * 0.45f) / (h * 0.39f)) * (w * 0.08f);
			for (int x = static_cast<int>(cx - hw); x <= static_cast<int>(cx + hw); ++x)
			{
				const bool edge = (hw - std::abs(x - cx) < 1.3f || y == static_cast<int>(h * 0.84f) - 1);
				if (edge)
					setPx(x, y, 28, 22, 24, 255);
				else if (y > static_cast<int>(h * 0.65f) && y < static_cast<int>(h * 0.70f))
					setPx(x, y, 72, 46, 30, 255); // belt
				else
					setPx(x, y, (x < cx) ? 196 : 168, (x < cx) ? 74 : 58, (x < cx) ? 64 : 52, 255);
			}
		}
		// Legs / boots
		for (int y = static_cast<int>(h * 0.84f); y < h - 3; ++y)
		{
			for (int side : { -1, 1 })
			{
				const int bx = static_cast<int>(cx + side * w * 0.12f);
				for (int x = bx - 3; x <= bx + 3; ++x)
					setPx(x, y, 38, 32, 34, 255);
			}
		}
		// Head + dark hair + eyes
		const float headCy = h * 0.28f;
		const float headR = w * 0.26f;
		for (int y = static_cast<int>(headCy - headR - 3); y <= static_cast<int>(headCy + headR + 1); ++y)
		{
			for (int x = static_cast<int>(cx - headR - 2); x <= static_cast<int>(cx + headR + 2); ++x)
			{
				const float dx = x - cx;
				const float dy = y - headCy;
				const float d = std::sqrt(dx * dx + dy * dy);
				if (d <= headR + 1.2f)
				{
					if (d > headR - 0.5f)
						setPx(x, y, 28, 22, 24, 255);
					else if (dy < -headR * 0.25f)
						setPx(x, y, 44, 34, 38, 255); // tousled dark hair
					else
						setPx(x, y, 238, 212, 184, 255);
				}
			}
		}
		setPx(static_cast<int>(cx - headR * 0.35f), static_cast<int>(headCy + 2), 25, 22, 28, 255);
		setPx(static_cast<int>(cx + headR * 0.35f), static_cast<int>(headCy + 2), 25, 22, 28, 255);
	}
	else if (pattern == "berry_bush")
	{
		const float cx = w * 0.5f;
		const float cy = h * 0.55f;
		const float rad = std::min(w, h) * 0.42f;
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const float dx = (x - cx) / rad;
				const float dy = (y - cy) / (rad * 0.85f);
				const float bump = 0.08f * std::sin(std::atan2(dy, dx) * 6.0f);
				const float d = std::sqrt(dx * dx + dy * dy);
				if (d < 1.0f + bump)
				{
					if (d > 0.88f + bump)
						setPx(x, y, 22, 54, 28, 255);
					else
					{
						const int topLit = (dy < -0.15f) ? 24 : ((dy > 0.35f) ? -18 : 0);
						setPx(x, y, static_cast<uint8>(std::clamp(44 + topLit, 0, 255)),
						      static_cast<uint8>(std::clamp(132 + topLit, 0, 255)),
						      static_cast<uint8>(std::clamp(56 + topLit, 0, 255)), 255);
					}
				}
			}
		}
		const Vec2 berries[4] = {
			{ 0.36f, 0.42f },
			{ 0.60f, 0.38f },
			{ 0.48f, 0.62f },
			{ 0.68f, 0.58f }
		};
		for (const Vec2 &bp : berries)
		{
			const int bx = static_cast<int>(bp.x * w);
			const int by = static_cast<int>(bp.y * h);
			for (int dy = -3; dy <= 3; ++dy)
			{
				for (int dx = -3; dx <= 3; ++dx)
				{
					if (dx * dx + dy * dy <= 9)
						setPx(bx + dx, by + dy, (dx < 0 && dy < 0) ? 248 : 206, (dx < 0 && dy < 0) ? 90 : 34, 58, 255);
				}
			}
		}
	}
	else if (pattern == "boulder")
	{
		const float cx = w * 0.5f;
		const float cy = h * 0.58f;
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const float dx = (x - cx) / (w * 0.43f);
				const float dy = (y - cy) / (h * 0.36f);
				const float d = std::abs(dx) * 0.35f + std::sqrt(dx * dx + dy * dy) * 0.72f;
				if (d < 1.0f)
				{
					if (d > 0.89f)
						setPx(x, y, 44, 48, 56, 255);
					else
					{
						const int shade = (dy < -0.25f) ? 34 : ((dy > 0.25f) ? -24 : 0);
						setPx(x, y, static_cast<uint8>(std::clamp(132 + shade, 0, 255)),
						      static_cast<uint8>(std::clamp(138 + shade, 0, 255)),
						      static_cast<uint8>(std::clamp(148 + shade, 0, 255)), 255);
					}
				}
			}
		}
	}
	else if (pattern == "campfire")
	{
		const float cx = w * 0.5f;
		const float cy = h * 0.64f;
		// Stone ring + crossed logs
		for (int s = 0; s < 8; ++s)
		{
			const float ang = static_cast<float>(s) * (TWO_PI / 8.0f);
			const int sx = static_cast<int>(cx + std::cos(ang) * w * 0.34f);
			const int sy = static_cast<int>(cy + std::sin(ang) * h * 0.20f);
			for (int dy = -4; dy <= 4; ++dy)
				for (int dx = -5; dx <= 5; ++dx)
					if (dx * dx * 0.6f + dy * dy <= 14.0f)
						setPx(sx + dx, sy + dy, 118, 122, 130, 255);
		}
		// Flame teardrop
		for (int y = static_cast<int>(h * 0.14f); y < static_cast<int>(h * 0.72f); ++y)
		{
			const float t = (y - h * 0.14f) / (h * 0.58f);
			const float hw = std::sin(t * PI) * (w * 0.24f);
			for (int x = static_cast<int>(cx - hw); x <= static_cast<int>(cx + hw); ++x)
			{
				const float core = 1.0f - std::abs(x - cx) / std::max(1.0f, hw);
				if (core > 0.55f && t > 0.45f)
					setPx(x, y, 255, 244, 158, 255);
				else if (core > 0.22f)
					setPx(x, y, 252, 168, 42, 255);
				else
					setPx(x, y, 226, 78, 24, 255);
			}
		}
	}
	else if (pattern == "berry_item")
	{
		const float cx = w * 0.5f;
		const float cy = h * 0.56f;
		const float rad = std::min(w, h) * 0.34f;
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const float d = std::hypot(x - cx, y - cy);
				if (d <= rad + 1.0f)
				{
					if (d > rad - 0.6f)
						setPx(x, y, 64, 16, 26, 255);
					else if ((x - cx) < -rad * 0.2f && (y - cy) < -rad * 0.2f)
						setPx(x, y, 252, 120, 136, 255);
					else
						setPx(x, y, 216, 38, 64, 255);
				}
			}
		}
		for (int dy = -2; dy <= 0; ++dy)
			for (int dx = 0; dx <= 4; ++dx)
				setPx(static_cast<int>(cx) + dx, static_cast<int>(cy - rad) + dy, 68, 178, 72, 255);
	}
	else if (pattern == "cloud_wisp")
	{
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const float dx = (x + 0.5f - w * 0.5f) / (w * 0.45f);
				const float dy = (y + 0.5f - h * 0.5f) / (h * 0.40f);
				const float d2 = dx * dx + dy * dy;
				const float falloff = std::clamp(1.0f - d2, 0.0f, 1.0f);
				setPx(x, y, r, g, b, static_cast<uint8>(falloff * falloff * static_cast<float>(a)));
			}
		}
	}
	else if (pattern == "ui_card" || pattern == "ui_button")
	{
		const bool isBtn = (pattern == "ui_button");
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const bool cornerCut = ((x == 0 || x == w - 1) && (y == 0 || y == h - 1));
				if (cornerCut)
					continue;
				const bool border = (x == 0 || y == 0 || x == w - 1 || y == h - 1 ||
				                     ((x == 1 || x == w - 2) && (y == 1 || y == h - 2)));
				if (border)
				{
					const bool topHilite = (y <= 1);
					setPx(x, y, topHilite ? 96 : 64, topHilite ? 112 : 76, topHilite ? 138 : 96, 240);
				}
				else
				{
					const int grad = isBtn ? ((h / 2 - y) / 2) : 0;
					setPx(x, y, static_cast<uint8>(std::clamp(static_cast<int>(r) + grad, 0, 255)),
					      static_cast<uint8>(std::clamp(static_cast<int>(g) + grad, 0, 255)),
					      static_cast<uint8>(std::clamp(static_cast<int>(b) + grad, 0, 255)), a);
				}
			}
		}
	}
	else
	{
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				uint8 pr = r, pg = g, pb = b, pa = a;
				if (pattern == "circle")
				{
					const float dx = (x + 0.5f - w * 0.5f) / (w * 0.45f);
					const float dy = (y + 0.5f - h * 0.5f) / (h * 0.45f);
					if (dx * dx + dy * dy > 1.0f)
						pa = 0;
				}
				else if (pattern == "checker")
				{
					if (((x / 8) + (y / 8)) % 2 == 1)
					{
						pr = static_cast<uint8>(r * 0.8f);
						pg = static_cast<uint8>(g * 0.8f);
						pb = static_cast<uint8>(b * 0.8f);
					}
				}
				else if (pattern == "frame")
				{
					if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
					{
						pr = static_cast<uint8>(std::min(255, r + 40));
						pg = static_cast<uint8>(std::min(255, g + 40));
						pb = static_cast<uint8>(std::min(255, b + 40));
					}
				}
				setPx(x, y, pr, pg, pb, pa);
			}
		}
	}

	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(path).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	const int ok = stbi_write_png(path.c_str(), w, h, 4, pixels.data(), w * 4);
	lua_pushboolean(L, ok != 0 ? 1 : 0);
	return 1;
}

int ed_generateNormalMapPng(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const std::string path = s->resolveProjectPath(luaL_checkstring(L, 1));
	const int w = static_cast<int>(luaL_checkinteger(L, 2));
	const int h = static_cast<int>(luaL_checkinteger(L, 3));

	std::vector<uint8> pixels(static_cast<size_t>(w) * h * 4, 255);
	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			const float nx = ((x + 0.5f) / w) * 2.0f - 1.0f;
			const float ny = ((y + 0.5f) / h) * 2.0f - 1.0f;
			const float lenSq = nx * nx + ny * ny;
			Vec3 n(0.0f, 0.0f, 1.0f);
			if (lenSq < 1.0f)
				n = glm::normalize(Vec3(nx * 0.7f, -ny * 0.7f, std::sqrt(std::max(0.05f, 1.0f - lenSq))));
			const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
			pixels[idx + 0] = static_cast<uint8>((n.x * 0.5f + 0.5f) * 255.0f);
			pixels[idx + 1] = static_cast<uint8>((n.y * 0.5f + 0.5f) * 255.0f);
			pixels[idx + 2] = static_cast<uint8>((n.z * 0.5f + 0.5f) * 255.0f);
			pixels[idx + 3] = 255;
		}
	}

	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(path).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	const int ok = stbi_write_png(path.c_str(), w, h, 4, pixels.data(), w * 4);
	lua_pushboolean(L, ok != 0 ? 1 : 0);
	return 1;
}

int ed_generateWav(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const std::string path = s->resolveProjectPath(luaL_checkstring(L, 1));
	const float freqHz = static_cast<float>(luaL_optnumber(L, 2, 440.0));
	const float durationSec = static_cast<float>(luaL_optnumber(L, 3, 0.25));
	const uint32 sampleRate = 22050;
	const uint32 numSamples = static_cast<uint32>(std::max(100.0f, durationSec * sampleRate));
	const uint32 dataSize = numSamples * 2;

	std::vector<uint8> wav(44 + dataSize, 0);
	auto putU32 = [&](size_t off, uint32 v) {
		wav[off + 0] = static_cast<uint8>(v & 0xFF);
		wav[off + 1] = static_cast<uint8>((v >> 8) & 0xFF);
		wav[off + 2] = static_cast<uint8>((v >> 16) & 0xFF);
		wav[off + 3] = static_cast<uint8>((v >> 24) & 0xFF);
	};
	auto putU16 = [&](size_t off, uint16 v) {
		wav[off + 0] = static_cast<uint8>(v & 0xFF);
		wav[off + 1] = static_cast<uint8>((v >> 8) & 0xFF);
	};
	std::memcpy(&wav[0], "RIFF", 4);
	putU32(4, 36 + dataSize);
	std::memcpy(&wav[8], "WAVEfmt ", 8);
	putU32(16, 16);
	putU16(20, 1);
	putU16(22, 1);
	putU32(24, sampleRate);
	putU32(28, sampleRate * 2);
	putU16(32, 2);
	putU16(34, 16);
	std::memcpy(&wav[36], "data", 4);
	putU32(40, dataSize);

	for (uint32 i = 0; i < numSamples; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
		const float env = 1.0f - (static_cast<float>(i) / static_cast<float>(numSamples));
		const int16 sample = static_cast<int16>(std::sin(TWO_PI * freqHz * t) * env * 8000.0f);
		wav[44 + i * 2 + 0] = static_cast<uint8>(sample & 0xFF);
		wav[44 + i * 2 + 1] = static_cast<uint8>((sample >> 8) & 0xFF);
	}

	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path(path).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, ec);

	std::ofstream out(path, std::ios::out | std::ios::binary);
	out.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
	lua_pushboolean(L, out.good() ? 1 : 0);
	return 1;
}

int ed_exportGame(lua_State *L)
{
	auto *s = getSession(L);
	if (!s)
		return 0;
	const std::string outDir = luaL_checkstring(L, 1);
	const std::string exeName = luaL_optstring(L, 2, "");
	const ExportResult res = s->exportGame(outDir, exeName);
	lua_pushboolean(L, res.success ? 1 : 0);
	lua_pushstring(L, res.executablePath.c_str());
	return 2;
}

int ed_stepSim(lua_State *L)
{
	auto *s = getSession(L);
	if (s)
		s->stepSimulation(static_cast<float>(luaL_optnumber(L, 1, 1.0 / 60.0)));
	return 0;
}

int ed_fsList(lua_State *L)
{
	auto *s = getSession(L);
	lua_newtable(L);
	if (!s)
		return 1;
	const char *dir = luaL_optstring(L, 1, "");
	const auto entries = s->vfs().listDirectory(dir);
	for (size_t i = 0; i < entries.size(); ++i)
	{
		lua_newtable(L);
		lua_pushstring(L, entries[i].name.c_str());
		lua_setfield(L, -2, "name");
		lua_pushstring(L, entries[i].virtualPath.c_str());
		lua_setfield(L, -2, "path");
		lua_pushboolean(L, entries[i].isDirectory ? 1 : 0);
		lua_setfield(L, -2, "isDirectory");
		lua_pushinteger(L, static_cast<lua_Integer>(entries[i].fileSize));
		lua_setfield(L, -2, "size");
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	return 1;
}

int ed_fsCreateFolder(lua_State *L)
{
	auto *s = getSession(L);
	const char *vpath = luaL_checkstring(L, 1);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const FileOpResult r = s->createFolder(vpath);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.resultPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_fsCreateFile(lua_State *L)
{
	auto *s = getSession(L);
	const char *vpath = luaL_checkstring(L, 1);
	const char *content = luaL_optstring(L, 2, "");
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const FileOpResult r = s->createFile(vpath, content);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.resultPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_fsMove(lua_State *L)
{
	auto *s = getSession(L);
	const char *src = luaL_checkstring(L, 1);
	const char *dst = luaL_checkstring(L, 2);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const FileOpResult r = s->movePath(src, dst);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.resultPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_fsCopy(lua_State *L)
{
	auto *s = getSession(L);
	const char *src = luaL_checkstring(L, 1);
	const char *dst = luaL_checkstring(L, 2);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const FileOpResult r = s->copyPath(src, dst);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.resultPath.c_str() : r.errorMessage.c_str());
	return 2;
}

int ed_fsDelete(lua_State *L)
{
	auto *s = getSession(L);
	const char *vpath = luaL_checkstring(L, 1);
	if (!s)
	{
		lua_pushboolean(L, 0);
		lua_pushstring(L, "No session");
		return 2;
	}
	const FileOpResult r = s->deletePath(vpath);
	lua_pushboolean(L, r.success ? 1 : 0);
	lua_pushstring(L, r.success ? r.resultPath.c_str() : r.errorMessage.c_str());
	return 2;
}

}

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

bool EditorLuaRunner::executeFile(EditorSession &session, const std::string &scriptPath, std::string &outError)
{
	std::ifstream in(scriptPath, std::ios::in | std::ios::binary);
	if (!in.is_open())
	{
		outError = "Failed to open editor Lua script: " + scriptPath;
		return false;
	}
	std::ostringstream oss;
	oss << in.rdbuf();
	return executeString(session, oss.str(), scriptPath, outError);
}

bool EditorLuaRunner::executeString(EditorSession &session, const std::string &code, const std::string &chunkName, std::string &outError)
{
	lua_State *L = luaL_newstate();
	if (!L)
	{
		outError = "Failed to create Lua state";
		return false;
	}

	luaL_openlibs(L);
	lua_pushlightuserdata(L, &session);
	lua_setfield(L, LUA_REGISTRYINDEX, "__verya_editor_session");

	static const luaL_Reg editorFuncs[] = {
		{ "projectNew",           ed_projectNew           },
		{ "projectOpen",          ed_projectOpen          },
		{ "projectClose",         ed_projectClose         },
		{ "projectDelete",        ed_projectDelete        },
		{ "projectDir",           ed_projectDir           },
		{ "isDirty",              ed_isDirty              },
		{ "assetScan",            ed_assetScan            },
		{ "assetUuid",            ed_assetUuid            },
		{ "assetImport",          ed_assetImport          },
		{ "assetRename",          ed_assetRename          },
		{ "sceneNew",             ed_sceneNew             },
		{ "sceneLoad",            ed_sceneLoad            },
		{ "sceneSave",            ed_sceneSave            },
		{ "sceneRename",          ed_sceneRename          },
		{ "entityCreate",         ed_entityCreate         },
		{ "entityDelete",         ed_entityDelete         },
		{ "entityFind",           ed_entityFind           },
		{ "entitySetActive",      ed_entitySetActive      },
		{ "entityChangeType",     ed_entityChangeType     },
		{ "entityCopy",           ed_entityCopy           },
		{ "entityPaste",          ed_entityPaste          },
		{ "componentSet",         ed_componentSet         },
		{ "componentRemove",      ed_componentRemove      },
		{ "prefabSave",           ed_prefabSave           },
		{ "prefabInstantiate",    ed_prefabInstantiate    },
		{ "setLighting",          ed_setLighting          },
		{ "setPostProcess",       ed_setPostProcess       },
		{ "undo",                 ed_undo                 },
		{ "redo",                 ed_redo                 },
		{ "setLanguage",          ed_setLanguage          },
		{ "writeTextFile",        ed_writeTextFile        },
		{ "generatePng",          ed_generatePng          },
		{ "generateNormalMapPng", ed_generateNormalMapPng },
		{ "generateWav",          ed_generateWav          },
		{ "exportGame",           ed_exportGame           },
		{ "stepSimulation",       ed_stepSim              },
		{ "fsList",               ed_fsList               },
		{ "fsCreateFolder",       ed_fsCreateFolder       },
		{ "fsCreateFile",         ed_fsCreateFile         },
		{ "fsMove",               ed_fsMove               },
		{ "fsCopy",               ed_fsCopy               },
		{ "fsDelete",             ed_fsDelete             },
		{ nullptr,                nullptr                 }
	};

	lua_newtable(L);
	luaL_setfuncs(L, editorFuncs, 0);
	lua_setglobal(L, "editor");

	const std::string name = "@" + chunkName;
	if (luaL_loadbuffer(L, code.c_str(), code.size(), name.c_str()) != LUA_OK)
	{
		const char *err = lua_tostring(L, -1);
		outError = err ? err : "Lua syntax error";
		lua_close(L);
		return false;
	}

	if (lua_pcall(L, 0, 0, 0) != LUA_OK)
	{
		const char *err = lua_tostring(L, -1);
		outError = err ? err : "Lua runtime error";
		lua_close(L);
		return false;
	}

	lua_close(L);
	return true;
}

}
