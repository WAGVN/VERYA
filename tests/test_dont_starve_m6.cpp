#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/core/Time.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/export/GameExporter.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/ui/UISystem.h>

#include <cstdlib>
#include <filesystem>

TEST_CASE("M6 End-to-End: Build Don't Starve Prototype purely via CLI from empty dir, verify gameplay from VPAK, and run exported exe")
{
	const std::filesystem::path projDir = std::filesystem::temp_directory_path() / "verya_m6_ds_proj";
	const std::filesystem::path distDir = std::filesystem::temp_directory_path() / "verya_m6_ds_dist";
	const std::filesystem::path shotPath = std::filesystem::temp_directory_path() / "verya_m6_ds_screenshot.png";
	std::error_code ec;
	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(distDir, ec);
	std::filesystem::remove(shotPath, ec);
	std::filesystem::create_directories(projDir, ec);

	// Set target export dir for build_prototype.lua
	_putenv_s("VERYA_DS_EXPORT_DIR", distDir.string().c_str());

	const std::string builderScript = std::string(VERYA_SOURCE_DIR) + "/samples/dont_starve_proto/build_prototype.lua";
	REQUIRE(std::filesystem::exists(builderScript));

	// 1. Build entire project & export purely through CliRunner (no manual GUI edits!)
	CHECK(verya::CliRunner::runArgs({ "script", projDir.string(), builderScript }) == 0);

	const std::filesystem::path exportedExe = distDir / "DontStarveProto.exe";
	const std::filesystem::path exportedPak = distDir / "game.vpak";
	const std::filesystem::path exportedCfg = distDir / "verya_game.json";
	REQUIRE(std::filesystem::exists(exportedExe));
	REQUIRE(std::filesystem::exists(exportedPak));
	REQUIRE(std::filesystem::exists(exportedCfg));

	// 2. Load exported game.vpak via ArchiveMount and verify survival gameplay loop
	verya::VFS pakVfs;
	auto arc = std::make_unique<verya::ArchiveMount>();
	REQUIRE(arc->open(exportedPak.string()));
	pakVfs.mount(std::move(arc));

	verya::AssetDatabase assetDb;
	REQUIRE(assetDb.indexFromVFS(pakVfs) >= 15);

	verya::Scene scene("LoadedSurvival");
	std::string sceneJson;
	REQUIRE(pakVfs.readString("scenes/main.vscene", sceneJson));
	REQUIRE(verya::SceneSerializer::deserializeFromString(scene, sceneJson));

	verya::Input input;
	verya::PhysicsWorld2D physics;
	verya::ParticleSystem particles;
	verya::AudioEngine audio;
	audio.initialize(&pakVfs);
	verya::UISystem ui;
	verya::Time clock;
	verya::LuaEngine lua;
	REQUIRE(lua.initialize());
	lua.bindSubsystems(&scene, &pakVfs, &assetDb, &input, &physics, &audio, &particles, &clock);
	lua.startSceneScripts();

	const verya::Entity player = scene.findByName("SurvivorPlayer");
	REQUIRE(player.isValid());
	const verya::Entity invLabel = scene.findByName("HUD_InventoryLabel");
	const verya::Entity hpLabel = scene.findByName("HUD_HealthLabel");
	const verya::Entity sanityBar = scene.findByName("HUD_SanityBar");
	const verya::Entity hungerBar = scene.findByName("HUD_HungerBar");
	REQUIRE(invLabel.isValid());
	REQUIRE(hpLabel.isValid());

	auto stepFrame = [&](float dt) {
		physics.step(scene, dt);
		verya::PseudoHeightSystem::update(scene, dt);
		particles.update(scene, dt);
		ui.update(scene, input, 1280, 720, [&](const verya::UIEvent &ev) {
			lua.dispatchUIEvent(ev);
		});
		lua.update(dt);
		audio.update(&scene, dt);
		input.beginFrame();
	};

	// Walk right toward PineTree_1 at (70, 20)
	input.setKeyState(verya::KeyCode::D, true);
	for (int i = 0; i < 20; ++i)
		stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::D, false);
	CHECK(scene.registry().get<verya::Transform2DComponent>(player).position.x > 5.0f);

	// Harvest tree with 'E' -> gives +2 Wood & drops berry with PseudoHeight bounce
	input.setKeyState(verya::KeyCode::E, true);
	stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::E, false);
	stepFrame(1.0f / 60.0f);
	CHECK(scene.registry().get<verya::UIElementComponent>(invLabel).text.find("Wood: 2") != std::string::npos);

	// Advance to Night ('N'), verify ambient dims and sanity drains in darkness
	input.setKeyState(verya::KeyCode::N, true);
	stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::N, false);
	for (int i = 0; i < 60; ++i)
		stepFrame(1.0f / 60.0f);
	CHECK(scene.lighting().ambientIntensity < 0.35f);
	const float nightSanity = scene.registry().get<verya::UIElementComponent>(sanityBar).progress;
	CHECK(nightSanity < 1.0f);

	// Craft Campfire ('C') -> spawns Campfire with Light2D + particles and restores sanity!
	input.setKeyState(verya::KeyCode::C, true);
	stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::C, false);
	for (int i = 0; i < 60; ++i)
		stepFrame(1.0f / 60.0f);
	CHECK(particles.totalActiveParticles() > 0);
	const float warmedSanity = scene.registry().get<verya::UIElementComponent>(sanityBar).progress;
	CHECK(warmedSanity > nightSanity);

	// Eat Berry ('B') -> restores hunger
	const float beforeHunger = scene.registry().get<verya::UIElementComponent>(hungerBar).progress;
	input.setKeyState(verya::KeyCode::B, true);
	stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::B, false);
	CHECK(scene.registry().get<verya::UIElementComponent>(hungerBar).progress > beforeHunger);

	// Toggle Language ('L') -> HUD updates to Simplified Chinese!
	input.setKeyState(verya::KeyCode::L, true);
	stepFrame(1.0f / 60.0f);
	input.setKeyState(verya::KeyCode::L, false);
	CHECK(scene.registry().get<verya::UIElementComponent>(hpLabel).text.find("生命") != std::string::npos);

	CHECK(lua.errors().empty());
	verya::Localization::instance().setLanguage(verya::Language::EN);
	lua.shutdown();
	audio.shutdown();

	// 3. Execute the actual exported standalone executable & save verification screenshot.
	// The exported game needs a real Vulkan device, so probe for one first and skip cleanly on GPU-less CI.
	verya::VulkanContext gpuProbe;
	verya::VulkanContextDesc probeDesc;
	probeDesc.appName = "VeryaM6GpuProbe";
	probeDesc.headless = true;
	probeDesc.enableValidation = false;
	if (verya_test::requireGpuOrSkip(gpuProbe, probeDesc, "M6 exported exe run"))
	{
		gpuProbe.shutdown();
		const std::string runCmd = "\"\"" + exportedExe.string() + "\" --smoke-frames 15 --screenshot \"" + shotPath.string() + "\"\"";
		CHECK(std::system(runCmd.c_str()) == 0);
		CHECK(std::filesystem::exists(shotPath));
		CHECK(std::filesystem::file_size(shotPath) > 500);
	}

	std::filesystem::remove(shotPath, ec);
	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(distDir, ec);
}
