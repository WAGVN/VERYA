#include <doctest/doctest.h>
#include "TestHelpers.h"
#include <verya/assets/AssetManager.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/Prefab.h>
#include <verya/ecs/Scene.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/EditorSession.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/graphics/RenderPipeline2D.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/ui/UISystem.h>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

std::filesystem::path makeTempTestDir(const std::string &suffix)
{
	const std::filesystem::path p = std::filesystem::temp_directory_path() / ("verya_m8_" + suffix);
	std::error_code ec;
	std::filesystem::remove_all(p, ec);
	std::filesystem::create_directories(p, ec);
	return p;
}

void writeMinimalWav(const std::filesystem::path &path)
{
	std::filesystem::create_directories(path.parent_path());
	std::vector<verya::uint8> wav(44 + 800, 0);
	const char *riff = "RIFF";
	const char *wave = "WAVE";
	const char *fmt = "fmt ";
	const char *data = "data";
	std::memcpy(&wav[0], riff, 4);
	verya::uint32 chunkSz = 36 + 800;
	std::memcpy(&wav[4], &chunkSz, 4);
	std::memcpy(&wav[8], wave, 4);
	std::memcpy(&wav[12], fmt, 4);
	verya::uint32 sub1 = 16;
	verya::uint16 pcm = 1, ch = 1;
	verya::uint32 sr = 8000, br = 16000;
	verya::uint16 ba = 2, bps = 16;
	verya::uint32 dataSz = 800;
	std::memcpy(&wav[16], &sub1, 4);
	std::memcpy(&wav[20], &pcm, 2);
	std::memcpy(&wav[22], &ch, 2);
	std::memcpy(&wav[24], &sr, 4);
	std::memcpy(&wav[28], &br, 4);
	std::memcpy(&wav[32], &ba, 2);
	std::memcpy(&wav[34], &bps, 2);
	std::memcpy(&wav[36], data, 4);
	std::memcpy(&wav[40], &dataSz, 4);
	std::ofstream out(path, std::ios::binary);
	out.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
}

} // namespace

TEST_CASE("M8 B2/B3 - Hierarchy world transforms, cycle safety, O(1) findByUUID, multi-component each")
{
	verya::Scene scene("M8Hierarchy");
	auto &reg = scene.registry();

	const verya::Entity parent = scene.createEntity("Parent");
	const verya::Entity child = scene.createEntity("Child", parent);
	const verya::Entity grand = scene.createEntity("GrandChild", child);

	reg.get<verya::Transform2DComponent>(parent).position = verya::Vec2(100.0f, 50.0f);
	reg.get<verya::Transform2DComponent>(parent).rotationDeg = 90.0f;
	reg.get<verya::Transform2DComponent>(parent).scale = verya::Vec2(2.0f, 2.0f);

	reg.get<verya::Transform2DComponent>(child).position = verya::Vec2(10.0f, 0.0f);
	reg.get<verya::Transform2DComponent>(grand).position = verya::Vec2(0.0f, 5.0f);

	// Cycle check must reject attaching parent under grandchild
	CHECK_FALSE(scene.setParent(parent, grand));
	CHECK_FALSE(scene.setParent(parent, parent));

	scene.updateWorldTransforms();
	const auto &childWt = reg.get<verya::WorldTransform2DComponent>(child);
	const auto &grandWt = reg.get<verya::WorldTransform2DComponent>(grand);
	// (10, 0) rotated 90 deg * scale 2 = (0, 20) + (100, 50) = (100, 70)
	CHECK(std::abs(childWt.position.x - 100.0f) < 0.01f);
	CHECK(std::abs(childWt.position.y - 70.0f) < 0.01f);
	// (10, 5) rotated 90 deg * scale 2 = (-10, 20) + (100, 50) = (90, 70)
	CHECK(std::abs(grandWt.position.x - 90.0f) < 0.01f);
	CHECK(std::abs(grandWt.position.y - 70.0f) < 0.01f);

	// activeInHierarchy propagation
	reg.get<verya::TagComponent>(parent).active = false;
	scene.updateWorldTransforms();
	CHECK_FALSE(reg.get<verya::WorldTransform2DComponent>(grand).activeInHierarchy);

	// O(1) findByUUID across serialization roundtrip
	const verya::UUID grandUuid = reg.get<verya::TagComponent>(grand).uuid;
	CHECK(scene.findByUUID(grandUuid) == grand);
	const std::string saved = verya::SceneSerializer::serializeToString(scene);
	verya::Scene reloaded;
	REQUIRE(verya::SceneSerializer::deserializeFromString(reloaded, saved));
	const verya::Entity reloadedGrand = reloaded.findByUUID(grandUuid);
	CHECK(reloadedGrand.isValid());
	CHECK(reloaded.registry().get<verya::TagComponent>(reloadedGrand).name == "GrandChild");

	// Multi-component Registry::each<A, B>
	reg.emplace<verya::SpriteComponent>(child);
	int pairCount = 0;
	reg.each<verya::Transform2DComponent, verya::SpriteComponent>([&](verya::Entity e, verya::Transform2DComponent &, verya::SpriteComponent &) {
		CHECK(e == child);
		++pairCount;
	});
	CHECK(pairCount == 1);
}

TEST_CASE("M8 B4b/B4c/B4e - VFS AnimationLibrary, Localization, AudioSource2D lifecycle")
{
	const std::filesystem::path dir = makeTempTestDir("vfs_subsystems");
	std::filesystem::create_directories(dir / "assets/animations");
	std::filesystem::create_directories(dir / "assets/localization");
	writeMinimalWav(dir / "assets/audio/hum.wav");

	{
		std::ofstream out(dir / "assets/animations/hero.anim.json");
		out << R"({ "clips": { "walk": { "playMode": "loop", "frames": [
			{ "duration": 0.05, "uv": [0.0, 0.0, 0.5, 1.0] },
			{ "duration": 0.05, "uv": [0.5, 0.0, 0.5, 1.0] }
		] } } })";
	}
	{
		std::ofstream out(dir / "assets/localization/strings.json");
		out << R"({ "en": { "m8.greet": "Hello M8" }, "zh-CN": { "m8.greet": "你好 M8" } })";
	}
	{
		std::ofstream out(dir / "assets/localization/zh-CN.json");
		out << R"({ "m8.sub": "副标题" })";
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	verya::AssetDatabase db;
	db.scanDirectory(dir.string());

	verya::Scene scene("AnimAudioScene");
	const verya::Entity actor = scene.createEntity("Actor");
	scene.registry().emplace<verya::SpriteComponent>(actor);
	auto &anim = scene.registry().emplace<verya::AnimatorComponent>(actor);
	anim.currentClip = "walk";

	verya::AnimationLibrary lib;
	REQUIRE(lib.loadFromVFS(vfs, db, &scene));
	CHECK(lib.findClip("walk") != nullptr);
	verya::AnimationSystem::update(scene, lib, 0.06f);
	CHECK(scene.registry().get<verya::AnimatorComponent>(actor).frameIndex == 1);
	CHECK(std::abs(scene.registry().get<verya::SpriteComponent>(actor).uvRect.x - 0.5f) < 1e-4f);

	auto &loc = verya::Localization::instance();
	REQUIRE(loc.loadFromVFS(vfs));
	loc.setLanguage(verya::Language::ZH_CN);
	CHECK(loc.get("m8.greet") == "你好 M8");
	CHECK(loc.get("m8.sub") == "副标题");
	loc.setLanguage(verya::Language::EN);
	CHECK(loc.get("m8.greet") == "Hello M8");

	verya::AudioEngine audio;
	REQUIRE(audio.initialize(&vfs));
	auto &src = scene.registry().emplace<verya::AudioSource2DComponent>(actor);
	src.audio.pathHint = "assets/audio/hum.wav";
	src.loop = true;
	src.playOnStart = true;

	audio.update(&scene, 0.016f);
	CHECK(audio.activeSfxCount() == 1);
	scene.destroyEntity(actor);
	audio.update(&scene, 0.016f);
	CHECK(audio.activeSfxCount() == 0);
	audio.shutdown();

	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("M8 B5 - Lua VFS require and onDestroy lifecycle")
{
	const std::filesystem::path dir = makeTempTestDir("lua_vfs");
	std::filesystem::create_directories(dir / "scripts/utils");

	{
		std::ofstream out(dir / "scripts/utils/math_extra.lua");
		out << "local M = {}\nfunction M.double(v) return v * 2 end\nreturn M\n";
	}
	{
		std::ofstream out(dir / "scripts/agent.lua");
		out << R"(
local mx = require("utils.math_extra")
_G.M8_REQ_VAL = 0
_G.M8_DESTROY_COUNT = 0
function onCreate()
	_G.M8_REQ_VAL = mx.double(21)
end
function onDestroy()
	_G.M8_DESTROY_COUNT = _G.M8_DESTROY_COUNT + 1
end
)";
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	verya::AssetDatabase db;
	db.scanDirectory(dir.string());

	verya::Scene scene("LuaM8");
	const verya::Entity e = scene.createEntity("LuaAgent");
	scene.registry().emplace<verya::ScriptComponent>(e).script.pathHint = "scripts/agent.lua";

	verya::LuaEngine lua;
	REQUIRE(lua.initialize());
	lua.bindSubsystems(&scene, &vfs, &db, nullptr, nullptr, nullptr, nullptr, nullptr);
	lua.startSceneScripts();
	lua.update(0.016f);
	CHECK(lua.errors().empty());

	// Destroy triggers onDestroy inside LuaEngine::update
	scene.destroyEntity(e);
	lua.update(0.016f);

	REQUIRE(lua.executeString("assert(_G.M8_REQ_VAL == 42 and _G.M8_DESTROY_COUNT == 1)", "verify_m8.lua"));
	lua.shutdown();

	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("M8 B7 - Undoable SetParent and InstantiatePrefab in EditorSession")
{
	const std::filesystem::path dir = makeTempTestDir("editor_cmds");
	{
		verya::EditorSession sess;
		REQUIRE(sess.createProject(dir.string(), "M8CmdTest"));
		const verya::Entity p = sess.createEntity("ParentNode");
		const verya::Entity c = sess.createEntity("ChildNode");
		const verya::Entity prefabChild = sess.createEntity("Nested", c);
		REQUIRE(prefabChild.isValid());
		REQUIRE(sess.savePrefab(c, "prefabs/unit.vprefab"));

		REQUIRE(sess.setEntityParent(c, p));
		CHECK(sess.scene().registry().get<verya::HierarchyComponent>(c).parent == p);
		CHECK(sess.undo());
		CHECK_FALSE(sess.scene().registry().get<verya::HierarchyComponent>(c).parent.isValid());
		CHECK(sess.redo());
		CHECK(sess.scene().registry().get<verya::HierarchyComponent>(c).parent == p);

		const size_t beforeCount = sess.scene().registry().aliveEntities().size();
		const verya::Entity spawned = sess.instantiatePrefab("prefabs/unit.vprefab", p);
		REQUIRE(spawned.isValid());
		CHECK(sess.scene().registry().aliveEntities().size() == beforeCount + 2);
		CHECK(sess.undo());
		CHECK(sess.scene().registry().aliveEntities().size() == beforeCount);
		CHECK(sess.redo());
		CHECK(sess.scene().registry().aliveEntities().size() == beforeCount + 2);
	}
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("M8 B8 - PhysicsWorld2D Static/Kinematic sync, runtime collider mutation, O(1) overlapAABB")
{
	verya::Scene scene("PhysicsM8");
	auto &reg = scene.registry();

	const verya::Entity wall = scene.createEntity("StaticWall");
	reg.get<verya::Transform2DComponent>(wall).position = verya::Vec2(100.0f, 0.0f);
	auto &wrb = reg.emplace<verya::RigidBody2DComponent>(wall);
	wrb.bodyType = verya::BodyType2D::STATIC;
	auto &wcol = reg.emplace<verya::Collider2DComponent>(wall);
	wcol.shape = verya::ColliderShape2D::BOX;
	wcol.halfExtents = verya::Vec2(20.0f, 20.0f);

	const verya::Entity dyn = scene.createEntity("DynBody");
	reg.get<verya::Transform2DComponent>(dyn).position = verya::Vec2(0.0f, 0.0f);
	reg.emplace<verya::RigidBody2DComponent>(dyn).bodyType = verya::BodyType2D::DYNAMIC;
	reg.emplace<verya::Collider2DComponent>(dyn).halfExtents = verya::Vec2(16.0f, 16.0f);

	verya::PhysicsWorld2D physics;
	physics.step(scene, 1.0f / 60.0f);

	// Move Static body via ECS Transform2D and verify Box2D tracks without overwriting Transform2D back
	reg.get<verya::Transform2DComponent>(wall).position = verya::Vec2(250.0f, 0.0f);
	physics.step(scene, 1.0f / 60.0f);
	CHECK(std::abs(reg.get<verya::Transform2DComponent>(wall).position.x - 250.0f) < 0.01f);

	const auto hitAtNewPos = physics.overlapAABB(verya::Rectf(240.0f, -10.0f, 20.0f, 20.0f));
	REQUIRE(hitAtNewPos.size() == 1);
	CHECK(hitAtNewPos[0] == wall);

	// Mutate collider radius dynamically from 20px box -> 120px circle and verify overlap expands
	auto &mutWallCol = reg.get<verya::Collider2DComponent>(wall);
	mutWallCol.shape = verya::ColliderShape2D::CIRCLE;
	mutWallCol.radius = 120.0f;
	physics.step(scene, 1.0f / 60.0f);
	const auto wideHit = physics.overlapAABB(verya::Rectf(140.0f, -5.0f, 10.0f, 10.0f));
	REQUIRE(wideHit.size() == 1);
	CHECK(wideHit[0] == wall);
}

TEST_CASE("M8 C3/C4/Log - VFS path traversal rejection, corrupt PakArchive bounds, O(1) Log ring buffer")
{
	const std::filesystem::path dir = makeTempTestDir("security");
	{
		std::ofstream out(dir / "safe.txt");
		out << "ok";
	}
	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	std::string content;
	CHECK(vfs.exists("safe.txt"));
	CHECK(vfs.readString("safe.txt", content));
	CHECK(content == "ok");
	CHECK_FALSE(vfs.exists("../secret.txt"));
	CHECK_FALSE(vfs.readString("sub/../../secret.txt", content));
	CHECK_FALSE(vfs.exists("C:/Windows/win.ini"));

	// Corrupt VPAK: valid magic, huge count overflowing file size
	const std::filesystem::path badPak = dir / "corrupt.vpak";
	{
		std::ofstream out(badPak, std::ios::binary);
		out.write("VPAK", 4);
		const verya::uint32 ver = 1, count = 500000000u, flags = 0;
		const verya::uint64 tocOff = 24;
		out.write(reinterpret_cast<const char *>(&ver), 4);
		out.write(reinterpret_cast<const char *>(&count), 4);
		out.write(reinterpret_cast<const char *>(&tocOff), 8);
		out.write(reinterpret_cast<const char *>(&flags), 4);
	}
	verya::PakArchive pak;
	CHECK_FALSE(pak.open(badPak.string()));

	// Log ring buffer wraparound ordering
	auto &log = verya::Log::instance();
	log.reset();
	log.setConsoleOutput(false);
	for (int i = 0; i < 600; ++i)
		log.write(verya::LogLevel::INFO, "M8Ring", "msg_" + std::to_string(i));
	const auto entries = log.recentEntries();
	CHECK(entries.size() == 512);
	CHECK(entries.front().message == "msg_88");
	CHECK(entries.back().message == "msg_599");
	log.reset();

	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("M8 B1/B4a/D4/D7 - Unified RenderPipeline2D resize, world-space Text2D, R8_UNORM in-place SDF atlas")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = true;
	desc.appName = "VeryaM8Test";
	if (!verya_test::requireGpuOrSkip(rhi, desc, "M8 RenderPipeline2D"))
		return;

	verya::RenderPipeline2D pipeline;
	REQUIRE(pipeline.initialize(rhi.device(), rhi.commandList()));

	{
		verya::SDFFont sdfFont;
		REQUIRE(sdfFont.loadFromFile("", 24.0f, 512));
		REQUIRE(sdfFont.ensureGlyphsForText("ABC"));
		REQUIRE(sdfFont.syncGpuTexture(rhi.device(), rhi.commandList()));
		nvrhi::ITexture *firstHandle = sdfFont.gpuTexture().handle();
		REQUIRE(firstHandle != nullptr);
		CHECK(firstHandle->getDesc().format == nvrhi::Format::R8_UNORM);

		// Adding glyphs updates the R8_UNORM atlas in-place without reallocating GPU texture handle
		REQUIRE(sdfFont.ensureGlyphsForText("测试中文XYZ"));
		REQUIRE(sdfFont.syncGpuTexture(rhi.device(), rhi.commandList()));
		CHECK(sdfFont.gpuTexture().handle() == firstHandle);

		verya::Texture2D whiteTex;
		whiteTex.createSolidColor(rhi.device(), rhi.commandList(), 255, 220, 180, 255, "M8White");
		verya::ResolvedSpriteTextures resolved;
		resolved.albedo = whiteTex.handle();
		resolved.sampler = whiteTex.sampler();
		resolved.pixelSize = verya::Vec2(64.0f, 64.0f);

		verya::Scene scene("PipelineM8");
		const verya::Entity s = scene.createEntity("Spr");
		scene.registry().emplace<verya::SpriteComponent>(s).size = verya::Vec2(120.0f, 120.0f);
		const verya::Entity txt = scene.createEntity("WorldTxt");
		scene.registry().get<verya::Transform2DComponent>(txt).position = verya::Vec2(-40.0f, 20.0f);
		auto &t2d = scene.registry().emplace<verya::Text2DComponent>(txt);
		t2d.text = "M8 World Text";
		t2d.outlineWidth = 1.5f;

		verya::RenderFrameCallbacks cbs;
		cbs.resolveTexture = [&](const verya::AssetRef &, const verya::AssetRef &) { return resolved; };
		cbs.defaultFont = &sdfFont;

		// Test multiple viewport resizes without Vulkan/NVRHI descriptor cache crashes
		const std::pair<verya::uint32, verya::uint32> sizes[] = {
			{ 640,  360 },
			{ 1280, 720 },
			{ 800,  600 }
		};
		for (const auto &sz : sizes)
		{
			scene.updateWorldTransforms();
			pipeline.ensureSize(sz.first, sz.second);
			CHECK(pipeline.shadowMaskRT().colorTexture()->getDesc().format == nvrhi::Format::R8_UNORM);
			verya::Camera2D cam(sz.first, sz.second);
			rhi.commandList()->open();
			pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, 0.5f, cbs);
			rhi.commandList()->close();
			rhi.device()->executeCommandList(rhi.commandList());
			rhi.waitIdle();
		}

		// Verify final render target has non-black pixels
		nvrhi::StagingTextureHandle stg = rhi.device()->createStagingTexture(pipeline.finalRT().colorTexture()->getDesc(), nvrhi::CpuAccessMode::Read);
		REQUIRE(stg != nullptr);
		rhi.commandList()->open();
		rhi.commandList()->copyTexture(stg, nvrhi::TextureSlice(), pipeline.finalRT().colorTexture(), nvrhi::TextureSlice());
		rhi.commandList()->close();
		rhi.device()->executeCommandList(rhi.commandList());
		rhi.waitIdle();

		size_t rowPitch = 0;
		const auto *mapped = static_cast<const verya::uint8 *>(rhi.device()->mapStagingTexture(stg, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
		REQUIRE(mapped != nullptr);
		const verya::uint8 *centerPx = mapped + (300 * rowPitch) + (400 * 4);
		CHECK((centerPx[0] + centerPx[1] + centerPx[2]) > 50);
		rhi.device()->unmapStagingTexture(stg);
	}

	pipeline.shutdown();
	rhi.shutdown();
}

TEST_CASE("M8.1 W2/B3r - Headless WorldTransform without render, transformless active propagation, each<A,B,C>, Prefab UUID index")
{
	verya::Scene scene("M81Ecs");
	auto &reg = scene.registry();

	const verya::Entity root = scene.createEntity("Root");
	const verya::Entity uiNode = scene.createEntity("TransformlessChild", root);
	reg.remove<verya::Transform2DComponent>(uiNode);
	reg.emplace<verya::UIElementComponent>(uiNode).interactive = true;

	reg.get<verya::Transform2DComponent>(root).position = verya::Vec2(50.0f, 25.0f);
	reg.get<verya::TagComponent>(root).active = false;
	// Must update cleanly without any Renderer/RenderPipeline2D present
	scene.updateWorldTransforms();
	REQUIRE(reg.has<verya::WorldTransform2DComponent>(uiNode));
	CHECK_FALSE(reg.get<verya::WorldTransform2DComponent>(uiNode).activeInHierarchy);
	CHECK(std::abs(reg.get<verya::WorldTransform2DComponent>(uiNode).position.x - 50.0f) < 1e-4f);

	// Prefab instantiateFromString immediately indexes UUIDs for O(1) lookup
	const verya::Entity templateRoot = scene.createEntity("Template");
	const verya::Entity templateChild = scene.createEntity("Sub", templateRoot);
	reg.emplace<verya::SpriteComponent>(templateChild);
	const std::string prefabText = verya::Prefab::serializeSubtreeToString(scene, templateRoot);

	const verya::Entity inst = verya::Prefab::instantiateFromString(scene, prefabText);
	REQUIRE(inst.isValid());
	const verya::UUID instUuid = reg.get<verya::TagComponent>(inst).uuid;
	CHECK(scene.findByUUID(instUuid) == inst);

	// 3-component each<A, B, C> mutable & const
	reg.emplace<verya::Light2DComponent>(templateChild);
	int countMut = 0;
	reg.each<verya::Transform2DComponent, verya::SpriteComponent, verya::Light2DComponent>(
	    [&](verya::Entity e, verya::Transform2DComponent &, verya::SpriteComponent &, verya::Light2DComponent &) {
		    CHECK(e == templateChild);
		    ++countMut;
	    });
	CHECK(countMut == 1);

	const verya::Registry &creg = reg;
	int countConst = 0;
	creg.each<verya::Transform2DComponent, verya::SpriteComponent, verya::Light2DComponent>(
	    [&](verya::Entity e, const verya::Transform2DComponent &, const verya::SpriteComponent &, const verya::Light2DComponent &) {
		    CHECK(e == templateChild);
		    ++countConst;
	    });
	CHECK(countConst == 1);
}

TEST_CASE("M8.1 W3/W4 - Physics world-space hierarchy, polygon vertex value mutation, Particles/UI/Lua scale")
{
	verya::Scene scene("M81Consumers");
	auto &reg = scene.registry();

	// Parented Static collider moves with parent
	const verya::Entity carrier = scene.createEntity("Carrier");
	reg.get<verya::Transform2DComponent>(carrier).position = verya::Vec2(200.0f, 100.0f);
	const verya::Entity childWall = scene.createEntity("ChildWall", carrier);
	reg.get<verya::Transform2DComponent>(childWall).position = verya::Vec2(50.0f, 0.0f);
	reg.emplace<verya::RigidBody2DComponent>(childWall).bodyType = verya::BodyType2D::STATIC;
	auto &pcol = reg.emplace<verya::Collider2DComponent>(childWall);
	pcol.shape = verya::ColliderShape2D::POLYGON;
	pcol.vertices = {
		verya::Vec2(-10.0f, -10.0f),
		verya::Vec2(10.0f, -10.0f),
		verya::Vec2(0.0f, 10.0f)
	};

	verya::PhysicsWorld2D physics;
	scene.updateWorldTransforms();
	physics.step(scene, 1.0f / 60.0f);

	// Hit at (250, 100) via parent (200,100) + local (50,0)
	auto hits = physics.overlapAABB(verya::Rectf(245.0f, 95.0f, 10.0f, 10.0f));
	REQUIRE(hits.size() == 1);
	CHECK(hits[0] == childWall);

	// Mutate SAME number of polygon vertices (shift right by +100px) and verify fixture rebuilds!
	auto &colMut = reg.get<verya::Collider2DComponent>(childWall);
	colMut.vertices = {
		verya::Vec2(90.0f, -10.0f),
		verya::Vec2(110.0f, -10.0f),
		verya::Vec2(100.0f, 10.0f)
	};
	physics.step(scene, 1.0f / 60.0f);
	CHECK(physics.overlapAABB(verya::Rectf(245.0f, 95.0f, 10.0f, 10.0f)).empty());
	auto shiftedHits = physics.overlapAABB(verya::Rectf(345.0f, 95.0f, 10.0f, 10.0f));
	REQUIRE(shiftedHits.size() == 1);
	CHECK(shiftedHits[0] == childWall);

	// Inactive parent suppresses ParticleSystem emission
	const verya::Entity emEnt = scene.createEntity("Emitter", carrier);
	auto &em = reg.emplace<verya::ParticleEmitterComponent>(emEnt);
	em.burstCount = 5;
	em.rate = 0.0f;
	reg.get<verya::TagComponent>(carrier).active = false;
	scene.updateWorldTransforms();

	verya::ParticleSystem particles;
	particles.update(scene, 0.016f);
	CHECK(particles.totalActiveParticles() == 0);

	// Re-activate parent -> emits at world position (200, 100)
	reg.get<verya::TagComponent>(carrier).active = true;
	scene.updateWorldTransforms();
	particles.update(scene, 0.016f);
	CHECK(particles.totalActiveParticles() == 5);

	// UISystem respects activeInHierarchy
	const verya::Entity uiGroup = scene.createEntity("HudGroup");
	reg.get<verya::TagComponent>(uiGroup).active = false;
	const verya::Entity btn = scene.createEntity("HiddenBtn", uiGroup);
	auto &uel = reg.emplace<verya::UIElementComponent>(btn);
	uel.widgetType = verya::UIWidgetType::BUTTON;
	uel.position = verya::Vec2(0.0f, 0.0f);
	uel.size = verya::Vec2(500.0f, 500.0f);
	uel.interactive = true;
	scene.updateWorldTransforms();
	verya::Input inp;
	verya::UISystem ui;
	const auto uiEvents = ui.update(scene, inp, 1280, 720);
	CHECK(uiEvents.empty());

	// Lua getWorldScale
	reg.get<verya::Transform2DComponent>(carrier).scale = verya::Vec2(2.0f, 3.0f);
	reg.get<verya::Transform2DComponent>(emEnt).scale = verya::Vec2(0.5f, 4.0f);
	verya::LuaEngine lua;
	REQUIRE(lua.initialize());
	lua.bindSubsystems(&scene, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
	const std::string checkScaleCode =
	    "local sx, sy = verya.transform.getWorldScale(" + std::to_string(emEnt.raw()) + ")\n" "assert(math.abs(sx - 1.0) < 0.001 and math.abs(sy - 12.0) < 0.001)";
	REQUIRE(lua.executeString(checkScaleCode, "scale_check.lua"));
	lua.shutdown();
}

TEST_CASE("M8.1 C1/W5 - AssetManager .meta filter importSettings, RenderPipeline2D lightmap & 50x resize soak")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = true;
	desc.appName = "VeryaM81GpuTest";
	if (!verya_test::requireGpuOrSkip(rhi, desc, "M8.1 AssetManager & RenderPipeline2D Soak"))
		return;

	const std::filesystem::path dir = makeTempTestDir("asset_mgr");
	std::filesystem::create_directories(dir / "assets");

	// Minimal valid 22-byte uncompressed 1x1 32-bit TGA (white pixel)
	const std::vector<verya::uint8> tgaWhite = {
		0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 32, 8, 255, 255, 255, 255
	};
	{
		std::ofstream out(dir / "assets/lin.tga", std::ios::binary);
		out.write(reinterpret_cast<const char *>(tgaWhite.data()), static_cast<std::streamsize>(tgaWhite.size()));
	}
	{
		std::ofstream metaOut(dir / "assets/lin.tga.meta");
		metaOut << R"({ "formatVersion": 1, "uuid": "11111111-1111-1111-1111-111111111111", "type": "texture", "importSettings": { "filter": "linear", "srgb": true } })";
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	verya::AssetDatabase db;
	db.scanDirectory(dir.string());

	{
		verya::AssetManager mgr;
		REQUIRE(mgr.initialize(rhi.device(), &vfs, &db));
		verya::AssetRef linRef;
		linRef.pathHint = "assets/lin.tga";
		verya::Texture2D *tex = mgr.getTexture(linRef);
		REQUIRE(tex != nullptr);
		CHECK(tex->sampler()->getDesc().minFilter == true); // Linear honored from .meta!
		CHECK(mgr.cachedTextureCount() == 1);
		rhi.waitIdle();
		mgr.invalidateTexture("assets/lin.tga");
		CHECK(mgr.cachedTextureCount() == 0);
		mgr.shutdown();

		verya::RenderPipeline2D pipeline;
		REQUIRE(pipeline.initialize(rhi.device(), rhi.commandList()));

		verya::Texture2D redLightmap;
		redLightmap.createSolidColor(rhi.device(), rhi.commandList(), 255, 0, 0, 255, "M81Lightmap");
		verya::Texture2D whiteSprite;
		whiteSprite.createSolidColor(rhi.device(), rhi.commandList(), 255, 255, 255, 255, "M81White");

		verya::Scene scene("M81Lightmap");
		const verya::Entity s = scene.createEntity("S");
		scene.registry().emplace<verya::SpriteComponent>(s).size = verya::Vec2(400.0f, 400.0f);
		scene.updateWorldTransforms();

		verya::RenderFrameCallbacks cbs;
		cbs.resolveTexture = [&](const verya::AssetRef &, const verya::AssetRef &) {
			verya::ResolvedSpriteTextures r;
			r.albedo = whiteSprite.handle();
			r.sampler = whiteSprite.sampler();
			r.pixelSize = verya::Vec2(400.0f, 400.0f);
			return r;
		};
		cbs.lightmapTexture = redLightmap.handle();

		// 50 consecutive viewport resize iterations verifying zero Vulkan/NVRHI validation errors
		for (int i = 0; i < 50; ++i)
		{
			const verya::uint32 w = 480u + static_cast<verya::uint32>((i % 7) * 80);
			const verya::uint32 h = 320u + static_cast<verya::uint32>((i % 5) * 60);
			pipeline.ensureSize(w, h);
			verya::Camera2D cam(w, h);
			rhi.commandList()->open();
			pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, 0.1f, cbs);
			rhi.commandList()->close();
			rhi.device()->executeCommandList(rhi.commandList());
			rhi.waitIdle();
		}
		CHECK(rhi.validationErrorCount() == 0);

		// Final frame rendered cleanly (red lightmap active over white sprite -> R significantly exceeds G/B)
		pipeline.ensureSize(320, 240);
		verya::Camera2D cam(320, 240);
		rhi.commandList()->open();
		pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, 0.1f, cbs);
		rhi.commandList()->close();
		rhi.device()->executeCommandList(rhi.commandList());
		rhi.waitIdle();

		nvrhi::StagingTextureHandle stg = rhi.device()->createStagingTexture(pipeline.finalRT().colorTexture()->getDesc(), nvrhi::CpuAccessMode::Read);
		REQUIRE(stg != nullptr);
		rhi.commandList()->open();
		rhi.commandList()->copyTexture(stg, nvrhi::TextureSlice(), pipeline.finalRT().colorTexture(), nvrhi::TextureSlice());
		rhi.commandList()->close();
		rhi.device()->executeCommandList(rhi.commandList());
		rhi.waitIdle();

		size_t rowPitch = 0;
		const auto *mapped = static_cast<const verya::uint8 *>(rhi.device()->mapStagingTexture(stg, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
		REQUIRE(mapped != nullptr);
		const verya::uint8 *px = mapped + (120 * rowPitch) + (160 * 4);
		CHECK(px[0] > px[1] + 50);
		CHECK(px[0] > px[2] + 50);
		rhi.device()->unmapStagingTexture(stg);

		pipeline.shutdown();
	}

	rhi.shutdown();

	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
}
