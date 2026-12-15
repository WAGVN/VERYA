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
	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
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
			pixels[idx + 0] = pr;
			pixels[idx + 1] = pg;
			pixels[idx + 2] = pb;
			pixels[idx + 3] = pa;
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
		{ "projectDir",           ed_projectDir           },
		{ "assetScan",            ed_assetScan            },
		{ "assetUuid",            ed_assetUuid            },
		{ "sceneNew",             ed_sceneNew             },
		{ "sceneLoad",            ed_sceneLoad            },
		{ "sceneSave",            ed_sceneSave            },
		{ "entityCreate",         ed_entityCreate         },
		{ "entityDelete",         ed_entityDelete         },
		{ "entityFind",           ed_entityFind           },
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
