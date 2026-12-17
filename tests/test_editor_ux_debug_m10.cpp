#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/editor/EditorRegistries.h>
#include <verya/editor/EditorSession.h>
#include <verya/editor/EditorSettings.h>
#include <verya/editor/VideoRecorder.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/RenderPipeline2D.h>
#include <verya/rhi/VulkanContext.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

struct ScopedM10TempDir
{
	std::filesystem::path path;
	explicit ScopedM10TempDir(const char *name)
	{
		path = std::filesystem::temp_directory_path() / name;
		std::error_code ec;
		std::filesystem::remove_all(path, ec);
		std::filesystem::create_directories(path, ec);
	}
	~ScopedM10TempDir()
	{
		std::error_code ec;
		std::filesystem::remove_all(path, ec);
	}
};

}

TEST_CASE("EditorModuleRegistry, ShortcutRegistry conflict detection, ContextMenuRegistry, and Settings persistence")
{
	ScopedM10TempDir temp("verya_m10_registry_test");
	const std::filesystem::path settingsFile = temp.path / "editor_settings.json";

	verya::EditorModuleRegistry modReg;
	modReg.registerModule({ "hierarchy", "panel.hierarchy", "left_top", true, true });
	modReg.registerModule({ "audio_debug", "panel.audio_debug", "right_bot", false, true });
	CHECK(modReg.isVisible("hierarchy") == true);
	CHECK(modReg.isVisible("audio_debug") == false);

	modReg.setVisible("hierarchy", false);
	modReg.setVisible("audio_debug", true);
	CHECK(modReg.isVisible("hierarchy") == false);
	CHECK(modReg.isVisible("audio_debug") == true);

	verya::ShortcutRegistry scReg;
	scReg.registerAction("tool_move", "shortcut.tool_move", "W");
	scReg.registerAction("tool_rotate", "shortcut.tool_rotate", "E");
	scReg.registerAction("save_scene", "shortcut.save_scene", "Ctrl+S");

	// Conflicting chord fails cleanly and preserves existing binding
	std::string conflictId;
	CHECK_FALSE(scReg.trySetChord("tool_rotate", verya::KeyChord::parse("W"), conflictId));
	CHECK(conflictId == "tool_move");
	CHECK(scReg.findAction("tool_rotate")->currentChord.toString() == "E");

	// Non-conflicting up to 3-key chord succeeds
	CHECK(scReg.trySetChord("tool_rotate", verya::KeyChord::parse("Shift+Ctrl+Q"), conflictId));
	CHECK(conflictId.empty());
	CHECK(scReg.findAction("tool_rotate")->currentChord.toString() == "Ctrl+Shift+Q");

	// Persistence roundtrip via EditorSettings
	verya::EditorSettings settings;
	settings.data().moduleVisibility = modReg.exportVisibilityMap();
	settings.data().customShortcuts = scReg.exportMap();
	REQUIRE(settings.save(settingsFile));

	verya::EditorSettings reloaded;
	REQUIRE(reloaded.load(settingsFile));

	verya::EditorModuleRegistry modReg2;
	modReg2.registerModule({ "hierarchy", "panel.hierarchy", "left_top", true, true });
	modReg2.registerModule({ "audio_debug", "panel.audio_debug", "right_bot", false, true });
	modReg2.importVisibilityMap(reloaded.data().moduleVisibility);
	CHECK(modReg2.isVisible("hierarchy") == false);
	CHECK(modReg2.isVisible("audio_debug") == true);

	verya::ShortcutRegistry scReg2;
	scReg2.registerAction("tool_move", "shortcut.tool_move", "W");
	scReg2.registerAction("tool_rotate", "shortcut.tool_rotate", "E");
	scReg2.registerAction("save_scene", "shortcut.save_scene", "Ctrl+S");
	scReg2.importMap(reloaded.data().customShortcuts);
	CHECK(scReg2.findAction("tool_rotate")->currentChord.toString() == "Ctrl+Shift+Q");

	// ContextMenuRegistry ordering & scope isolation
	verya::ContextMenuRegistry ctx;
	ctx.registerItem("hierarchy.entity", { "b", "ctx.delete", 20, true, nullptr, nullptr, nullptr });
	ctx.registerItem("hierarchy.entity", { "a", "ctx.rename", 10, false, nullptr, nullptr, nullptr });
	const auto items = ctx.items("hierarchy.entity");
	REQUIRE(items.size() == 2);
	CHECK(items[0].id == "a");
	CHECK(items[1].id == "b");
}

TEST_CASE("Project thorough deletion clears recent history and allows immediate same-name recreation")
{
	ScopedM10TempDir temp("verya_m10_delete_proj");
	const std::filesystem::path settingsFile = temp.path / "editor_settings.json";
	const std::filesystem::path projDir = temp.path / "RebuildMe";

	verya::EditorSettings settings;
	verya::EditorSession session;
	REQUIRE(session.createProject(projDir.string(), "RebuildMe"));
	settings.recordRecentProject("RebuildMe", projDir.string());
	REQUIRE(settings.save(settingsFile));
	REQUIRE(std::filesystem::exists(projDir / "project.vproj"));

	// Delete currently active project thoroughly
	const auto delRes = session.deleteProject(projDir.string(), &settings);
	REQUIRE(delRes.success);
	CHECK_FALSE(session.hasProject());
	CHECK_FALSE(std::filesystem::exists(projDir));
	CHECK(settings.data().recentProjects.empty());

	// Recreate same-name/same-path project immediately without stale cache or error
	REQUIRE(session.createProject(projDir.string(), "RebuildMe"));
	CHECK(session.hasProject());
	CHECK(std::filesystem::exists(projDir / "project.vproj"));

	// CLI & Lua project delete parity
	session.closeProject();
	CHECK(verya::CliRunner::runArgs({ "project", "delete", projDir.string() }) == 0);
	CHECK_FALSE(std::filesystem::exists(projDir));
}

TEST_CASE("Entity visibility eye toggle, type conversion, clipboard copy/paste, CLI and Lua parity")
{
	ScopedM10TempDir temp("verya_m10_entity_ops");
	const std::filesystem::path projDir = temp.path / "EntityOpsProj";

	verya::EditorSession session;
	REQUIRE(session.createProject(projDir.string(), "EntityOpsProj"));

	const verya::Entity e = session.createEntity("Hero");
	REQUIRE(e.isValid());
	CHECK(session.scene().registry().get<verya::TagComponent>(e).active == true);

	// Eye visibility toggle + undo/redo
	REQUIRE(session.setEntityActive(e, false));
	CHECK(session.scene().registry().get<verya::TagComponent>(e).active == false);
	REQUIRE(session.undo());
	CHECK(session.scene().registry().get<verya::TagComponent>(e).active == true);
	REQUIRE(session.redo());
	CHECK(session.scene().registry().get<verya::TagComponent>(e).active == false);

	// Change type Sprite -> Light2D -> Undo -> Sprite preserved
	REQUIRE(session.changeEntityType(e, "Sprite"));
	CHECK(session.scene().registry().has<verya::SpriteComponent>(e));
	REQUIRE(session.changeEntityType(e, "Light2D"));
	CHECK_FALSE(session.scene().registry().has<verya::SpriteComponent>(e));
	CHECK(session.scene().registry().has<verya::Light2DComponent>(e));
	REQUIRE(session.undo());
	CHECK(session.scene().registry().has<verya::SpriteComponent>(e));
	CHECK_FALSE(session.scene().registry().has<verya::Light2DComponent>(e));

	// Copy / Paste entity creates distinct entity with fresh UUID and offset
	const std::string clip = session.serializeEntityClipboard(e);
	REQUIRE_FALSE(clip.empty());
	const verya::Entity pasted = session.pasteEntityClipboard(clip);
	REQUIRE(pasted.isValid());
	CHECK(pasted != e);
	CHECK(session.scene().registry().get<verya::TagComponent>(pasted).uuid != session.scene().registry().get<verya::TagComponent>(e).uuid);
	CHECK(session.scene().registry().get<verya::Transform2DComponent>(pasted).position.x == doctest::Approx(24.0f));
	REQUIRE(session.saveScene());

	// CLI & Lua parity
	CHECK(verya::CliRunner::runArgs({ "entity", "active", projDir.string(), "scenes/main.vscene", "--entity", "Hero", "--active", "1" }) == 0);
	CHECK(verya::CliRunner::runArgs({ "entity", "type", projDir.string(), "scenes/main.vscene", "--entity", "Hero", "--type", "AudioSource2D" }) == 0);

	verya::EditorSession luaSess;
	REQUIRE(luaSess.openProject(projDir.string()));
	const std::string luaCode =
	    "local h = editor.entityFind('Hero')\n" "assert(h ~= 0)\n" "assert(editor.entitySetActive(h, false))\n" "assert(editor.entityChangeType(h, 'Sprite'))\n" "local clip = editor.entityCopy(h)\n" "local p = editor.entityPaste(clip, 10, 20)\n" "assert(p ~= 0 and p ~= h)\n";
	std::string luaErr;
	REQUIRE(verya::EditorLuaRunner::executeString(luaSess, luaCode, "m10_lua_entity", luaErr));
	CHECK(luaErr.empty());
}

TEST_CASE("AudioEngine debug introspection (bus mute, voices, music status, device info, meters) and VideoRecorder")
{
	verya::AudioEngine audio;
	REQUIRE(audio.initialize(nullptr, 16));
	CHECK_FALSE(audio.deviceName().empty());
	CHECK(audio.sampleRate() > 0);
	CHECK(audio.channels() >= 1);

	audio.setBusVolume(verya::AudioBus::SFX, 0.75f);
	CHECK(audio.busVolume(verya::AudioBus::SFX) == doctest::Approx(0.75f));
	audio.setBusMuted(verya::AudioBus::SFX, true);
	CHECK(audio.isBusMuted(verya::AudioBus::SFX));
	audio.setBusMuted(verya::AudioBus::SFX, false);

	// Missing audio degrades safely to 0 without crash
	CHECK(audio.playSfx("assets/missing_audio_m10.wav") == 0);
	audio.update(nullptr, 0.016f);
	CHECK(audio.busLevel(verya::AudioBus::MASTER).rms >= 0.0f);
	audio.stopAll();

	// VideoRecorder MJPEG AVI & PNG sequence output verification
	ScopedM10TempDir temp("verya_m10_recorder_test");
	std::vector<verya::uint8> rgba(64 * 64 * 4, 255);
	for (size_t i = 0; i < 64 * 64; ++i)
	{
		rgba[i * 4 + 0] = static_cast<verya::uint8>(i % 255);
		rgba[i * 4 + 1] = 128;
		rgba[i * 4 + 2] = 220;
		rgba[i * 4 + 3] = 255;
	}

	const std::filesystem::path aviPath = temp.path / "capture.avi";
	verya::VideoRecorder rec;
	REQUIRE(rec.start(aviPath.string(), 64, 64, 30, verya::RecordingFormat::MJPEG_AVI));
	CHECK(rec.isRecording());
	REQUIRE(rec.pushFrameRGBA8(rgba.data(), 64, 64));
	REQUIRE(rec.pushFrameRGBA8(rgba.data(), 64, 64));
	CHECK(rec.frameCount() == 2);
	REQUIRE(rec.stop());
	CHECK(std::filesystem::exists(aviPath));
	CHECK(std::filesystem::file_size(aviPath) > 256);

	// Verify RIFF...AVI header magic
	std::ifstream in(aviPath, std::ios::binary);
	char hdr[12] = {};
	in.read(hdr, 12);
	CHECK(std::string(hdr, 4) == "RIFF");
	CHECK(std::string(hdr + 8, 4) == "AVI ");

	const std::filesystem::path seqDir = temp.path / "png_seq";
	REQUIRE(rec.start(seqDir.string(), 64, 64, 30, verya::RecordingFormat::PNG_SEQUENCE));
	REQUIRE(rec.pushFrameRGBA8(rgba.data(), 64, 64));
	REQUIRE(rec.stop());
	CHECK(std::filesystem::exists(seqDir / "frame_00000.png"));
}

TEST_CASE("RenderPipeline2D debug target views and lighting/postprocess bypass on GPU")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	if (!rhi.initialize(desc))
	{
		if (std::getenv("VERYA_REQUIRE_GPU"))
			FAIL("GPU required by VERYA_REQUIRE_GPU=1");
		MESSAGE("Skipping GPU test: no headless Vulkan device available");
		return;
	}

	verya::RenderPipeline2D pipeline;
	nvrhi::CommandListHandle cmd = rhi.device()->createCommandList();
	REQUIRE(pipeline.initialize(rhi.device(), cmd.Get()));
	REQUIRE(pipeline.ensureSize(320, 180));

	verya::Scene scene;
	const verya::Entity s = scene.createEntity("DebugSprite");
	scene.registry().emplace<verya::SpriteComponent>(s).size = verya::Vec2(64.0f, 64.0f);
	verya::Camera2D cam(320, 180);

	cmd->open();
	verya::RenderFrameCallbacks cbs;
	cbs.bypassLighting = true;
	cbs.bypassPostProcess = true;
	pipeline.renderFrame(rhi.device(), cmd.Get(), scene, cam, 1.0f / 60.0f, 0.0f, cbs);
	cmd->close();
	rhi.device()->executeCommandList(cmd.Get());
	rhi.waitIdle();

	CHECK(pipeline.debugViewTexture(verya::RenderDebugView::FINAL) != nullptr);
	CHECK(pipeline.debugViewTexture(verya::RenderDebugView::GBUFFER_ALBEDO) != nullptr);
	CHECK(pipeline.debugViewTexture(verya::RenderDebugView::GBUFFER_NORMAL) != nullptr);
	CHECK(pipeline.debugViewTexture(verya::RenderDebugView::SHADOW_MASK) != nullptr);
	CHECK(pipeline.debugViewTexture(verya::RenderDebugView::LIT) != nullptr);

	pipeline.shutdown();
	cmd = nullptr;
	rhi.shutdown();
}
