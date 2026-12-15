#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/core/ActionHistory.h>
#include <verya/core/Localization.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/editor/EditorSession.h>
#include <verya/graphics/DebugDraw2D.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/rhi/VulkanContext.h>

#include <cstdlib>
#include <filesystem>

TEST_CASE("EditorSession CommandBus undo/redo and CliRunner automation")
{
	const std::filesystem::path projDir = std::filesystem::temp_directory_path() / "verya_m5_cli_proj";
	std::error_code ec;
	std::filesystem::remove_all(projDir, ec);

	verya::EditorSession session;
	REQUIRE(session.createProject(projDir.string(), "CliTestProj"));

	const verya::Entity e1 = session.createEntity("Campfire");
	REQUIRE(e1.isValid());
	REQUIRE(session.setComponent(e1, "Transform2D", nlohmann::json{
	                                                    { "position", { 50.0f, 75.0f } }
    }));
	REQUIRE(session.setComponent(e1, "Light2D", nlohmann::json{
	                                                { "intensity", 2.5f   },
                                                    { "radius",    300.0f }
    }));
	CHECK(session.scene().findByName("Campfire").isValid());

	// Undo Light2D -> Light2D removed
	CHECK(session.undo());
	CHECK_FALSE(session.scene().registry().has<verya::Light2DComponent>(session.scene().findByName("Campfire")));
	// Redo Light2D -> restored
	CHECK(session.redo());
	CHECK(session.scene().registry().has<verya::Light2DComponent>(session.scene().findByName("Campfire")));

	// Undo Light2D, Undo Transform2D, Undo CreateEntity
	CHECK(session.undo());
	CHECK(session.undo());
	CHECK(session.undo());
	CHECK_FALSE(session.scene().findByName("Campfire").isValid());

	// Redo CreateEntity
	CHECK(session.redo());
	CHECK(session.scene().findByName("Campfire").isValid());

	// Verify CliRunner headless operations
	CHECK(verya::CliRunner::runArgs({ "entity", "create", projDir.string(), "scenes/main.vscene", "--name", "CliEntity" }) == 0);
	CHECK(verya::CliRunner::runArgs({ "component", "set", projDir.string(), "scenes/main.vscene", "--entity", "CliEntity", "--type", "Sprite", "--json", "{\"size\":[48,48]}" }) == 0);

	verya::EditorSession checkSession;
	REQUIRE(checkSession.openProject(projDir.string()));
	const verya::Entity cliEnt = checkSession.scene().findByName("CliEntity");
	REQUIRE(cliEnt.isValid());
	CHECK(checkSession.scene().registry().get<verya::SpriteComponent>(cliEnt).size.x == doctest::Approx(48.0f));

	std::filesystem::remove_all(projDir, ec);
}

TEST_CASE("Comprehensive Feature Showcase Scene exercises every component, DebugDraw2D, Lua API, and GPU rendering")
{
	const std::filesystem::path showcaseDir = std::filesystem::temp_directory_path() / "verya_m5_showcase";
	std::error_code ec;
	std::filesystem::remove_all(showcaseDir, ec);

	const std::string scriptPath = std::string(VERYA_SOURCE_DIR) + "/samples/feature_showcase/build_showcase.lua";
	REQUIRE(std::filesystem::exists(scriptPath));

	verya::EditorSession session;
	REQUIRE(session.createProject(showcaseDir.string(), "VeryaShowcase"));

	std::string err;
	REQUIRE(verya::EditorLuaRunner::executeFile(session, scriptPath, err));
	CHECK(err.empty());

	// Verify every major component exists in the assembled showcase scene
	const verya::Entity hero = session.scene().findByName("ShowcaseHero");
	const verya::Entity fire = session.scene().findByName("Campfire");
	const verya::Entity mapEnt = session.scene().findByName("WorldMap");
	const verya::Entity clouds = session.scene().findByName("ParallaxClouds");
	const verya::Entity hudBar = session.scene().findByName("HUD_Bar");
	REQUIRE(hero.isValid());
	REQUIRE(fire.isValid());
	REQUIRE(mapEnt.isValid());
	REQUIRE(clouds.isValid());
	REQUIRE(hudBar.isValid());

	// Step simulation 30 frames (exercises Box2D, Lua full API, isolated faulty script, particles, audio, pseudo-height)
	session.play();
	for (int i = 0; i < 30; ++i)
		session.stepSimulation(1.0f / 60.0f);

	CHECK(session.lua().isInstanceErrored(session.scene().findByName("FaultyTestEntity")));
	CHECK_FALSE(session.lua().isInstanceErrored(hero));
	CHECK(session.scene().registry().get<verya::Transform2DComponent>(hero).position.x > -40.0f);
	CHECK(session.scene().registry().get<verya::UIElementComponent>(hudBar).progress == doctest::Approx(0.85f));
	CHECK(session.particles().totalActiveParticles() > 0);
	verya::Localization::instance().setLanguage(verya::Language::EN);

	// GPU offscreen render of the showcase scene + DebugDraw2D
	verya::VulkanContext rhi;
	verya::VulkanContextDesc rhiDesc;
	rhiDesc.headless = true;
	rhiDesc.enableValidation = true;
	if (verya_test::requireGpuOrSkip(rhi, rhiDesc, "EditorShowcaseOffscreenTest"))
	{
		{
			verya::Renderer2D renderer;
			verya::Shadow2DSystem shadowSys;
			verya::Lighting2DPass lightingPass;
			verya::PostProcessPass postProcessPass;
			REQUIRE(renderer.initialize(rhi.device(), rhi.commandList()));
			REQUIRE(shadowSys.initialize(rhi.device()));
			REQUIRE(lightingPass.initialize(rhi.device(), rhi.commandList()));
			REQUIRE(postProcessPass.initialize(rhi.device(), rhi.commandList()));

			verya::RenderTarget2D gbuf, shadowRt, litRt, finalRt;
			REQUIRE(gbuf.createMRT(rhi.device(), 320, 240, nvrhi::Format::RGBA16_FLOAT, nvrhi::Format::RGBA8_UNORM, "Showcase_GBuf"));
			REQUIRE(shadowRt.create(rhi.device(), 320, 240, nvrhi::Format::RGBA8_UNORM, "Showcase_Shadow"));
			REQUIRE(litRt.create(rhi.device(), 320, 240, nvrhi::Format::RGBA16_FLOAT, "Showcase_Lit"));
			REQUIRE(finalRt.create(rhi.device(), 320, 240, nvrhi::Format::RGBA8_UNORM, "Showcase_Final"));

			verya::Camera2D cam(320, 240);
			auto *cmd = rhi.commandList();
			cmd->open();
			renderer.beginScene(cam);
			renderer.submitScene(session.scene());
			session.particles().submit(session.scene(), renderer);
			verya::DebugDraw2D::submitSceneDebug(session.scene(), cam, session.debugDrawFlags(), renderer);
			renderer.flush(cmd, gbuf.framebuffer(), true, verya::Color(0.05f, 0.06f, 0.1f, 1.0f), true);

			shadowSys.renderOccluderMask(cmd, session.scene(), cam, shadowRt);
			lightingPass.render(cmd, session.scene(), cam, gbuf.colorTexture(), gbuf.secondaryTexture(), shadowRt.colorTexture(), litRt.framebuffer());
			postProcessPass.render(cmd, session.scene().postProcess(), litRt.colorTexture(), finalRt.framebuffer(), 0.5f);
			cmd->close();
			rhi.device()->executeCommandList(cmd);

			CHECK(renderer.lastStats().submittedSprites > 5);
			CHECK(rhi.validationErrorCount() == 0);

			postProcessPass.shutdown();
			lightingPass.shutdown();
			shadowSys.shutdown();
			renderer.shutdown();
		}
		rhi.waitIdle();
		rhi.shutdown();
	}

	session.stop();
	std::filesystem::remove_all(showcaseDir, ec);
}
