#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/AssetRegistry.h>
#include <verya/assets/HotReload.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/core/Time.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/export/GameExporter.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/ui/UISystem.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {

std::vector<verya::uint8> makeSilentWav(uint32_t sampleRate = 22050, uint32_t numSamples = 2205)
{
	const uint32_t dataSize = numSamples * 2;
	const uint32_t riffSize = 36 + dataSize;
	std::vector<verya::uint8> wav(44 + dataSize, 0);
	auto putU32 = [&](size_t off, uint32_t v) {
		wav[off + 0] = static_cast<verya::uint8>(v & 0xFF);
		wav[off + 1] = static_cast<verya::uint8>((v >> 8) & 0xFF);
		wav[off + 2] = static_cast<verya::uint8>((v >> 16) & 0xFF);
		wav[off + 3] = static_cast<verya::uint8>((v >> 24) & 0xFF);
	};
	auto putU16 = [&](size_t off, uint16_t v) {
		wav[off + 0] = static_cast<verya::uint8>(v & 0xFF);
		wav[off + 1] = static_cast<verya::uint8>((v >> 8) & 0xFF);
	};
	std::memcpy(&wav[0], "RIFF", 4);
	putU32(4, riffSize);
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
	return wav;
}

}

TEST_CASE("PhysicsWorld2D Box2D movement, collision/sensor events, raycast, and overlap")
{
	verya::Scene scene("PhysicsTest");
	verya::PhysicsWorld2D physics(verya::Vec2(0.0f, 0.0f), 32.0f);

	int solidHits = 0;
	int sensorHits = 0;
	physics.setContactCallback([&](const verya::PhysicsContactEvent &ev) {
		if (ev.began)
		{
			if (ev.isSensor)
				++sensorHits;
			else
				++solidHits;
		}
	});

	const verya::Entity mover = scene.createEntity("Mover");
	scene.registry().get<verya::Transform2DComponent>(mover).position = verya::Vec2(-40.0f, 0.0f);
	auto &rbM = scene.registry().emplace<verya::RigidBody2DComponent>(mover);
	rbM.bodyType = verya::BodyType2D::DYNAMIC;
	rbM.linearDamping = 0.0f;
	auto &colM = scene.registry().emplace<verya::Collider2DComponent>(mover);
	colM.halfExtents = verya::Vec2(12.0f, 12.0f);

	const verya::Entity wall = scene.createEntity("Wall");
	scene.registry().get<verya::Transform2DComponent>(wall).position = verya::Vec2(32.0f, 0.0f);
	scene.registry().emplace<verya::RigidBody2DComponent>(wall).bodyType = verya::BodyType2D::STATIC;
	scene.registry().emplace<verya::Collider2DComponent>(wall).halfExtents = verya::Vec2(16.0f, 32.0f);

	const verya::Entity trigger = scene.createEntity("Trigger");
	scene.registry().get<verya::Transform2DComponent>(trigger).position = verya::Vec2(0.0f, 0.0f);
	scene.registry().emplace<verya::RigidBody2DComponent>(trigger).bodyType = verya::BodyType2D::STATIC;
	auto &colT = scene.registry().emplace<verya::Collider2DComponent>(trigger);
	colT.isSensor = true;
	colT.halfExtents = verya::Vec2(10.0f, 32.0f);

	physics.step(scene, 1.0f / 60.0f);
	physics.setLinearVelocity(mover, verya::Vec2(120.0f, 0.0f));

	for (int i = 0; i < 60; ++i)
		physics.step(scene, 1.0f / 60.0f);

	const verya::Vec2 finalPos = scene.registry().get<verya::Transform2DComponent>(mover).position;
	CHECK(finalPos.x > -40.0f);
	CHECK(finalPos.x < 32.0f); // Stopped by solid wall
	CHECK(sensorHits >= 1);
	CHECK(solidHits >= 1);

	const verya::RaycastHit2D hit = physics.raycast(verya::Vec2(-100.0f, 0.0f), verya::Vec2(100.0f, 0.0f));
	CHECK(hit.hit);
	CHECK(hit.entity.isValid());

	const auto overlapped = physics.overlapAABB(verya::Rectf(16.0f, -16.0f, 32.0f, 32.0f));
	CHECK(overlapped.size() >= 1);
}

TEST_CASE("ParticleSystem fixed-seed reproducibility")
{
	auto runSim = [](verya::uint64 seed) -> std::vector<verya::ParticleInstance> {
		verya::Scene s("PTest");
		const verya::Entity e = s.createEntity("Fire");
		auto &em = s.registry().emplace<verya::ParticleEmitterComponent>(e);
		em.seed = seed;
		em.rate = 30.0f;
		em.burstCount = 5;
		verya::ParticleSystem ps;
		for (int i = 0; i < 20; ++i)
			ps.update(s, 1.0f / 60.0f);
		const auto *ptr = ps.getParticles(e);
		return ptr ? *ptr : std::vector<verya::ParticleInstance>{};
	};

	const auto p1 = runSim(77777ULL);
	const auto p2 = runSim(77777ULL);
	REQUIRE(p1.size() > 5);
	REQUIRE(p1.size() == p2.size());
	for (size_t i = 0; i < p1.size(); ++i)
	{
		CHECK(p1[i].position.x == p2[i].position.x);
		CHECK(p1[i].position.y == p2[i].position.y);
		CHECK(p1[i].velocity.x == p2[i].velocity.x);
	}
}

TEST_CASE("AudioEngine 2D pan/attenuation, bus volumes, missing asset silence fallback, and VFS WAV")
{
	const auto leftSp = verya::AudioEngine::compute2DSpatial(verya::Vec2(0, 0), verya::Vec2(-320, 0), 80.0f, 800.0f, 640.0f);
	CHECK(leftSp.pan == doctest::Approx(-0.5f));
	CHECK(leftSp.attenuation < 1.0f);
	CHECK(leftSp.attenuation > 0.5f);

	const auto farSp = verya::AudioEngine::compute2DSpatial(verya::Vec2(0, 0), verya::Vec2(1200, 0), 80.0f, 800.0f, 640.0f);
	CHECK(farSp.pan == doctest::Approx(1.0f));
	CHECK(farSp.attenuation == doctest::Approx(0.0f));

	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "verya_audio_test";
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	{
		const auto wav = makeSilentWav();
		std::ofstream out(dir / "chop.wav", std::ios::out | std::ios::binary);
		out.write(reinterpret_cast<const char *>(wav.data()), static_cast<std::streamsize>(wav.size()));
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));

	verya::AudioEngine audio;
	REQUIRE(audio.initialize(&vfs, 16));
	audio.setBusVolume(verya::AudioBus::SFX, 0.75f);
	CHECK(audio.busVolume(verya::AudioBus::SFX) == doctest::Approx(0.75f));

	// Missing asset degrades gracefully to silence (returns 0, no crash)
	CHECK(audio.playSfx("missing_sound.wav") == 0);
	CHECK_FALSE(audio.playMusic("missing_music.wav"));

	// Valid WAV plays cleanly
	const verya::uint64 voiceId = audio.playSfx2D("chop.wav", verya::Vec2(100.0f, 0.0f));
	CHECK(voiceId != 0);
	CHECK(audio.playMusic("chop.wav", true, 0.8f, 0.2f));
	CHECK(audio.isMusicPlaying());
	audio.update(nullptr, 0.1f);
	audio.stopMusic(0.0f);
	CHECK_FALSE(audio.isMusicPlaying());
	audio.shutdown();

	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("UISystem hit-testing and click events")
{
	verya::Scene scene("UITest");
	const verya::Entity btn = scene.createEntity("CraftBtn");
	auto &el = scene.registry().emplace<verya::UIElementComponent>(btn);
	el.widgetType = verya::UIWidgetType::BUTTON;
	el.position = verya::Vec2(20.0f, 30.0f);
	el.size = verya::Vec2(120.0f, 40.0f);
	el.onClickAction = "craft_campfire";

	verya::Input input;
	verya::UISystem ui;
	int clicks = 0;

	input.beginFrame();
	input.setMousePosition(verya::Vec2(50.0f, 50.0f));
	input.setMouseButtonState(verya::MouseButton::LEFT, true);
	ui.update(scene, input, 1280, 720);

	input.beginFrame();
	input.setMouseButtonState(verya::MouseButton::LEFT, false);
	const auto events = ui.update(scene, input, 1280, 720, [&](const verya::UIEvent &ev) {
		if (ev.eventType == "click")
		{
			CHECK(ev.action == "craft_campfire");
			++clicks;
		}
	});
	CHECK(clicks == 1);
	CHECK_FALSE(events.empty());
}

TEST_CASE("LuaEngine executes verya.* API and isolates syntax/runtime errors with exact file:line")
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "verya_lua_test";
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir / "scripts", ec);

	{
		std::ofstream f(dir / "scripts/good.lua");
		f << "local ticks = 0\n"
		  << "function onCreate()\n"
		  << "  verya.pseudoHeight.set(SELF_ENTITY, 25.0, 0.0)\n"
		  << "  verya.postfx.setVignette(0.4, 0, 0, 0)\n"
		  << "  verya.i18n.setLanguage('zh-CN')\n"
		  << "end\n"
		  << "function onUpdate(dt)\n"
		  << "  ticks = ticks + 1\n"
		  << "  local x, y = verya.transform.getPosition(SELF_ENTITY)\n"
		  << "  verya.transform.setPosition(SELF_ENTITY, x + 5.0, y)\n"
		  << "end\n";
	}
	{
		std::ofstream f(dir / "scripts/bad_runtime.lua");
		f << "function onCreate()\n"
		  << "end\n"
		  << "function onUpdate(dt)\n"
		  << "  local x = nil\n"
		  << "  local y = x + 1\n" // line 5!
		  << "end\n";
	}
	{
		std::ofstream f(dir / "scripts/bad_syntax.lua");
		f << "function onUpdate(dt)\n"
		  << "  if true then\n"; // missing end on line 2
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	verya::AssetDatabase db;
	db.scanDirectory(dir.string());

	verya::Scene scene("LuaScene");
	const verya::Entity eGood = scene.createEntity("GoodEntity");
	scene.registry().emplace<verya::ScriptComponent>(eGood).script.pathHint = "scripts/good.lua";

	const verya::Entity eBadRt = scene.createEntity("BadRuntimeEntity");
	scene.registry().emplace<verya::ScriptComponent>(eBadRt).script.pathHint = "scripts/bad_runtime.lua";

	const verya::Entity eBadSyn = scene.createEntity("BadSyntaxEntity");
	scene.registry().emplace<verya::ScriptComponent>(eBadSyn).script.pathHint = "scripts/bad_syntax.lua";

	verya::Input input;
	verya::PhysicsWorld2D physics;
	verya::AudioEngine audio;
	audio.initialize(&vfs);
	verya::ParticleSystem particles;
	verya::Time clock;

	verya::LuaEngine lua;
	REQUIRE(lua.initialize());
	lua.bindSubsystems(&scene, &vfs, &db, &input, &physics, &audio, &particles, &clock);
	lua.startSceneScripts();
	lua.update(0.016f);
	lua.update(0.016f);

	// Good script ran cleanly despite sibling errors
	CHECK_FALSE(lua.isInstanceErrored(eGood));
	CHECK(scene.registry().get<verya::Transform2DComponent>(eGood).position.x == doctest::Approx(10.0f));
	CHECK(scene.registry().get<verya::PseudoHeightComponent>(eGood).zOffset == doctest::Approx(25.0f));
	CHECK(scene.postProcess().vignetteIntensity == doctest::Approx(0.4f));
	CHECK(verya::Localization::instance().language() == verya::Language::ZH_CN);
	verya::Localization::instance().setLanguage(verya::Language::EN);

	// Bad scripts isolated with exact file:line info
	CHECK(lua.isInstanceErrored(eBadRt));
	CHECK(lua.isInstanceErrored(eBadSyn));
	REQUIRE(lua.errors().size() >= 2);
	bool foundRtLine5 = false;
	for (const auto &err : lua.errors())
	{
		if (err.scriptPath.find("bad_runtime.lua") != std::string::npos && err.line == 5)
			foundRtLine5 = true;
	}
	CHECK(foundRtLine5);

	lua.shutdown();
	audio.shutdown();
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("Assets .meta UUID survives rename, extensible AssetRegistry, VPAK parity, HotReload, and GameExporter")
{
	const std::filesystem::path projDir = std::filesystem::temp_directory_path() / "verya_m4_export_proj";
	const std::filesystem::path distDir = std::filesystem::temp_directory_path() / "verya_m4_export_dist";
	std::error_code ec;
	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(distDir, ec);
	std::filesystem::create_directories(projDir / "assets", ec);
	std::filesystem::create_directories(projDir / "scenes", ec);

	// Create custom data asset and test .meta UUID survival on rename
	{
		std::ofstream f(projDir / "assets/item.custom", std::ios::out | std::ios::binary);
		f << "berry_heal=20\n";
	}

	verya::AssetDatabase db;
	db.scanDirectory(projDir.string());
	const verya::UUID origUuid = db.findUuidByPath("assets/item.custom");
	REQUIRE(origUuid.isValid());

	// Rename asset AND its .meta sidecar -> UUID resolves to new path!
	std::filesystem::rename(projDir / "assets/item.custom", projDir / "assets/renamed_berry.custom");
	std::filesystem::rename(projDir / "assets/item.custom.meta", projDir / "assets/renamed_berry.custom.meta");
	db.scanDirectory(projDir.string());
	CHECK(db.resolvePath(verya::AssetRef{ origUuid, "assets/item.custom" }) == "assets/renamed_berry.custom");

	// Extensible importer registration
	verya::VFS dirVfs;
	dirVfs.mount(std::make_unique<verya::DirectoryMount>(projDir.string()));
	verya::AssetRegistry reg;
	reg.registerImporter(".custom", [](const std::vector<verya::uint8> &bytes, const verya::AssetLoadContext &) -> std::any {
		return std::make_shared<std::string>(bytes.begin(), bytes.end());
	});
	auto loadedFromDir = reg.load<std::string>(verya::AssetRef{ origUuid, "" }, dirVfs, db);
	REQUIRE(loadedFromDir != nullptr);
	CHECK(*loadedFromDir == "berry_heal=20\n");

	// HotReload detection on file modification
	verya::HotReloadManager hot;
	hot.initialize(projDir.string());
	std::this_thread::sleep_for(std::chrono::milliseconds(30));
	{
		std::ofstream f(projDir / "assets/renamed_berry.custom", std::ios::out | std::ios::binary);
		f << "berry_heal=35\n";
	}
	std::string reloadedPath;
	hot.poll(db, &reg, [&](const std::string &vp, verya::AssetType) {
		reloadedPath = vp;
	});
	CHECK(reloadedPath == "assets/renamed_berry.custom");
	CHECK(hot.reloadCount() == 1);

	// Create main scene & export standalone project
	verya::Scene mainScene("ExportedTestScene");
	const verya::Entity cam = mainScene.createEntity("MainCamera");
	mainScene.registry().emplace<verya::Camera2DComponent>(cam);
	REQUIRE(verya::SceneSerializer::saveToFile(mainScene, (projDir / "scenes/main.vscene").string()));

	const std::string runtimeExe = verya::GameExporter::locateRuntimeExecutable();
	if (!runtimeExe.empty())
	{
		verya::ExportConfig expCfg;
		expCfg.projectDir = projDir.string();
		expCfg.outputDir = distDir.string();
		expCfg.executableName = "SmokeGame";
		expCfg.runtimeBinaryPath = runtimeExe;

		const verya::ExportResult exp = verya::GameExporter::exportProject(expCfg);
		REQUIRE(exp.success);
		CHECK(std::filesystem::exists(exp.executablePath));
		CHECK(std::filesystem::exists(exp.pakPath));
		CHECK(std::filesystem::exists(exp.configPath));

		// Verify ArchiveMount reads identical bytes as DirectoryMount
		verya::VFS pakVfs;
		auto arc = std::make_unique<verya::ArchiveMount>();
		REQUIRE(arc->open(exp.pakPath));
		pakVfs.mount(std::move(arc));
		std::string pakContent;
		REQUIRE(pakVfs.readString("assets/renamed_berry.custom", pakContent));
		CHECK(pakContent == "berry_heal=35\n");

		// Execute exported standalone game executable for 3 smoke frames.
		// The exported game needs a real Vulkan device, so probe for one first and skip cleanly on GPU-less CI.
		verya::VulkanContext gpuProbe;
		verya::VulkanContextDesc probeDesc;
		probeDesc.appName = "VeryaM4GpuProbe";
		probeDesc.headless = true;
		probeDesc.enableValidation = false;
		if (verya_test::requireGpuOrSkip(gpuProbe, probeDesc, "M4 exported exe run"))
		{
			gpuProbe.shutdown();
			const std::string cmd = "\"" + exp.executablePath + "\" --smoke-frames 3";
			CHECK(std::system(cmd.c_str()) == 0);
		}
	}

	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(distDir, ec);
}
