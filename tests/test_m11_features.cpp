#include <doctest/doctest.h>

#include <verya/animation/KeyframeTimeline.h>
#include <verya/animation/TweenSystem.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/AssetMeta.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Localization.h>
#include <verya/ecs/Components.h>
#include <verya/ecs/Scene.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/editor/EditorSession.h>
#include <verya/editor/EditorSettings.h>
#include <verya/editor/VideoRecorder.h>
#include <verya/export/GameExporter.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/RenderPipeline2D.h>
#include <verya/platform/Input.h>
#include <verya/platform/Paths.h>
#include <verya/platform/Window.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/video/VideoPlayer.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace verya;

namespace {

std::filesystem::path makeTempDir(const std::string &tag)
{
	const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path p = std::filesystem::temp_directory_path() / ("verya_m11_" + tag + "_" + std::to_string(tick));
	std::error_code ec;
	std::filesystem::remove_all(p, ec);
	std::filesystem::create_directories(p, ec);
	return p;
}

bool requireGpuOrWarn(const char *testName)
{
	const char *env = std::getenv("VERYA_REQUIRE_GPU");
	if (env && std::string(env) == "1")
		return true;
	(void)testName;
	return false;
}

} // namespace

TEST_CASE("M11 P0 Bugs: Delete text unification, zero shortcut hints in UI strings, safe Window scale")
{
	auto &loc = Localization::instance();

	// Bug 1: Delete text unified to Delete / 删除 & Viewport renamed to 视窗
	loc.setLanguage(Language::EN);
	CHECK(loc.get("action.delete") == "Delete");
	CHECK(loc.get("entity.delete") == "Delete");
	CHECK(loc.get("hierarchy.delete_title") == "Delete");
	CHECK(loc.get("ctx.delete") == "Delete...");
	CHECK(loc.get("fs.delete_title") == "Delete");
	CHECK(loc.get("window.mode.borderless") == "Borderless Window");
	// Bug 3: No shortcut strings leaked in UI text
	CHECK(loc.get("settings.tooltip").find("Ctrl") == std::string::npos);
	CHECK(loc.get("settings.effective_scale").find("Ctrl") == std::string::npos);
	CHECK(loc.get("hierarchy.delete_confirm").find("Ctrl") == std::string::npos);

	loc.setLanguage(Language::ZH_CN);
	CHECK(loc.get("action.delete") == "删除");
	CHECK(loc.get("entity.delete") == "删除");
	CHECK(loc.get("hierarchy.delete_title") == "删除");
	CHECK(loc.get("ctx.delete") == "删除...");
	CHECK(loc.get("fs.delete_title") == "删除");
	CHECK(loc.get("panel.viewport") == "视窗");
	CHECK(loc.get("action.exit") == "退出");
	CHECK(loc.get("viewport.snap") == "吸附");
	CHECK(loc.get("viewport.focus") == "聚焦");
	CHECK(loc.get("window.mode.borderless") == "无边框窗口");
	CHECK(loc.get("settings.tooltip").find("Ctrl") == std::string::npos);
	CHECK(loc.get("settings.effective_scale").find("Ctrl") == std::string::npos);
	CHECK(loc.get("hierarchy.delete_confirm").find("Ctrl") == std::string::npos);

	// Bug 5: Video asset type inference
	CHECK(AssetMeta::inferTypeFromExtension("cutscenes/intro.mp4") == AssetType::VIDEO);
	CHECK(AssetMeta::inferTypeFromExtension("cutscenes/intro.mkv") == AssetType::VIDEO);
	CHECK(AssetMeta::inferTypeFromExtension("cutscenes/intro.webm") == AssetType::VIDEO);
	CHECK(AssetMeta::inferTypeFromExtension("cutscenes/intro.avi") == AssetType::VIDEO);

	// Bug 6: Window::contentScale, isIconified, and WindowMode helpers safe fallback before creation
	Window w;
	CHECK(w.isIconified());
	CHECK(w.windowMode() == WindowMode::WINDOWED);
	w.setWindowMode(WindowMode::BORDERLESS);
	CHECK(w.windowMode() == WindowMode::WINDOWED);
	CHECK(Window::modeToString(WindowMode::WINDOWED) == "windowed");
	CHECK(Window::modeToString(WindowMode::BORDERLESS) == "borderless");
	CHECK(Window::modeToString(WindowMode::FULLSCREEN) == "fullscreen");
	CHECK(Window::modeFromString("borderless") == WindowMode::BORDERLESS);
	CHECK(Window::modeFromString("fullscreen") == WindowMode::FULLSCREEN);
	CHECK(Window::modeFromString("unknown_mode") == WindowMode::WINDOWED);
	float sx = 0.0f;
	float sy = 0.0f;
	w.contentScale(sx, sy);
	CHECK(sx == doctest::Approx(1.0f));
	CHECK(sy == doctest::Approx(1.0f));

	// EditorSettings windowMode + legacy layoutSchemaVersion migration check
	const std::filesystem::path cfgDir = makeTempDir("settings_mode");
	const std::filesystem::path cfgPath = cfgDir / "editor_settings.json";
	{
		std::ofstream legacyOut(cfgPath, std::ios::out | std::ios::binary | std::ios::trunc);
		legacyOut << R"({"language":"zh-CN","windowMode":"borderless"})";
	}
	EditorSettings loadedCfg;
	REQUIRE(loadedCfg.load(cfgPath));
	CHECK(loadedCfg.data().language == "zh-CN");
	CHECK(loadedCfg.data().windowMode == "borderless");
	CHECK(loadedCfg.data().layoutSchemaVersion == 1);
	loadedCfg.data().layoutSchemaVersion = EditorSettings::CURRENT_LAYOUT_SCHEMA_VERSION;
	REQUIRE(loadedCfg.save(cfgPath));
	EditorSettings reloadedCfg;
	REQUIRE(reloadedCfg.load(cfgPath));
	CHECK(reloadedCfg.data().windowMode == "borderless");
	CHECK(reloadedCfg.data().layoutSchemaVersion == EditorSettings::CURRENT_LAYOUT_SCHEMA_VERSION);
	std::error_code cfgEc;
	std::filesystem::remove_all(cfgDir, cfgEc);

	loc.setLanguage(Language::EN);
}

TEST_CASE("M11 P1 VFS Writable DirectoryMount, ReadOnly ArchiveMount, and Path Traversal Guard")
{
	const std::filesystem::path root = makeTempDir("vfs_rw");
	const std::filesystem::path pakFile = makeTempDir("vfs_pak") / "test.vpak";

	{
		VFS vfs;
		vfs.mount(std::make_unique<DirectoryMount>(Paths::toUtf8(root)));
		CHECK(vfs.isWritable());
		CHECK(vfs.createDirectory("assets/textures"));
		CHECK(vfs.directoryExists("assets/textures"));
		CHECK(vfs.writeString("assets/textures/readme.txt", "hello verya"));
		CHECK(vfs.exists("assets/textures/readme.txt"));

		// Path traversal rejection
		CHECK_FALSE(vfs.writeString("../escape.txt", "bad"));
		CHECK_FALSE(vfs.createDirectory("../../bad_dir"));
		CHECK_FALSE(vfs.removePath("C:/Windows/System32", true));
		CHECK_FALSE(vfs.movePath("assets/textures/readme.txt", "../outside.txt"));

		const auto entries = vfs.listDirectory("assets");
		REQUIRE(entries.size() == 1);
		CHECK(entries[0].isDirectory);
		CHECK(entries[0].name == "textures");

		CHECK(vfs.copyPath("assets/textures/readme.txt", "assets/textures/copy.txt"));
		CHECK(vfs.exists("assets/textures/copy.txt"));
		CHECK(vfs.movePath("assets/textures/copy.txt", "assets/moved.txt"));
		CHECK_FALSE(vfs.exists("assets/textures/copy.txt"));
		CHECK(vfs.exists("assets/moved.txt"));

		std::string text;
		CHECK(vfs.readString("assets/moved.txt", text));
		CHECK(text == "hello verya");

		CHECK(vfs.removePath("assets/moved.txt"));
		CHECK_FALSE(vfs.exists("assets/moved.txt"));
	}

	// Build a .vpak and verify ArchiveMount listDirectory succeeds while writes are rejected
	std::vector<PakBuildInput> pakInputs;
	PakBuildInput p1;
	p1.uuid = UUID::generate();
	p1.virtualPath = "assets/audio/sfx.wav";
	p1.bytes = { 'R', 'I', 'F', 'F' };
	pakInputs.push_back(std::move(p1));
	PakBuildInput p2;
	p2.uuid = UUID::generate();
	p2.virtualPath = "scenes/main.vscene";
	p2.bytes = { '{', '}' };
	pakInputs.push_back(std::move(p2));
	REQUIRE(PakArchive::writeArchive(Paths::toUtf8(pakFile), pakInputs));

	{
		VFS pakVfs;
		auto arc = std::make_unique<ArchiveMount>();
		REQUIRE(arc->open(Paths::toUtf8(pakFile)));
		pakVfs.mount(std::move(arc));
		CHECK_FALSE(pakVfs.isWritable());
		CHECK_FALSE(pakVfs.createDirectory("assets/new_dir"));
		CHECK_FALSE(pakVfs.writeString("assets/new.txt", "nope"));
		CHECK_FALSE(pakVfs.removePath("scenes/main.vscene"));

		const auto rootList = pakVfs.listDirectory("");
		REQUIRE(rootList.size() == 2);
		CHECK(rootList[0].isDirectory);
		const auto audioList = pakVfs.listDirectory("assets/audio");
		REQUIRE(audioList.size() == 1);
		CHECK_FALSE(audioList[0].isDirectory);
		CHECK(audioList[0].name == "sfx.wav");
	}

	std::error_code ec;
	std::filesystem::remove_all(root, ec);
	std::filesystem::remove_all(pakFile.parent_path(), ec);
}

TEST_CASE("M11 P1 EditorSession File System CommandBus Undo/Redo & .meta UUID preservation + CLI + Lua")
{
	const std::filesystem::path projRoot = makeTempDir("fs_session");
	EditorSession session;
	REQUIRE(session.createProject(Paths::toUtf8(projRoot), "FsTestProj"));

	// Create folder & file via CommandBus
	REQUIRE(session.createFolder("assets/custom").success);
	REQUIRE(session.createFile("assets/custom/hero.lua", "return 42").success);
	const UUID origUuid = session.assetDb().findUuidByPath("assets/custom/hero.lua");
	REQUIRE(origUuid.isValid());

	// Move preserves UUID, including moving directly to Project Root ("")
	const FileOpResult mv = session.movePath("assets/custom/hero.lua", "scripts");
	REQUIRE(mv.success);
	CHECK(mv.resultPath == "scripts/hero.lua");
	CHECK(session.assetDb().findUuidByPath("scripts/hero.lua") == origUuid);

	const FileOpResult mvRoot = session.movePath("scripts/hero.lua", "");
	REQUIRE(mvRoot.success);
	CHECK(mvRoot.resultPath == "hero.lua");
	CHECK(session.assetDb().findUuidByPath("hero.lua") == origUuid);
	REQUIRE(session.movePath("hero.lua", "scripts").success);

	// Folder rename preserves folder without appending spurious extensions and supports Undo
	const AssetRenameResult renDir = session.renameAsset("assets/custom", "renamed_custom");
	REQUIRE(renDir.success);
	CHECK(renDir.newVirtualPath == "assets/renamed_custom");
	CHECK(session.vfs().directoryExists("assets/renamed_custom"));
	CHECK_FALSE(session.vfs().directoryExists("assets/custom"));
	REQUIRE(session.undo());
	CHECK(session.vfs().directoryExists("assets/custom"));

	// Copy creates fresh non-colliding UUID
	const FileOpResult cp = session.copyPath("scripts/hero.lua", "scripts");
	REQUIRE(cp.success);
	CHECK(cp.resultPath == "scripts/hero_copy.lua");
	const UUID copyUuid = session.assetDb().findUuidByPath("scripts/hero_copy.lua");
	CHECK(copyUuid.isValid());
	CHECK(copyUuid != origUuid);

	// Recursive folder delete & Undo restores file and UUID
	REQUIRE(session.createFolder("assets/pack").success);
	REQUIRE(session.createFile("assets/pack/a.lua", "a = 1").success);
	const UUID packUuid = session.assetDb().findUuidByPath("assets/pack/a.lua");
	REQUIRE(packUuid.isValid());

	REQUIRE(session.deletePath("assets/pack").success);
	CHECK_FALSE(session.vfs().directoryExists("assets/pack"));

	REQUIRE(session.undo());
	CHECK(session.vfs().directoryExists("assets/pack"));
	CHECK(session.vfs().exists("assets/pack/a.lua"));
	CHECK(session.assetDb().findUuidByPath("assets/pack/a.lua") == packUuid);

	REQUIRE(session.redo());
	CHECK_FALSE(session.vfs().exists("assets/pack/a.lua"));

	// EditorLuaRunner parity
	std::string luaErr;
	const bool luaOk = EditorLuaRunner::executeString(
	    session,
	    "local ok, p = editor.fsCreateFolder('assets/lua_dir')\n" "assert(ok and p == 'assets/lua_dir')\n" "local entries = editor.fsList('assets')\n" "assert(#entries >= 1)\n",
	    "test_fs.lua",
	    luaErr);
	CHECK_MESSAGE(luaOk, luaErr);

	// CliRunner parity
	CHECK(CliRunner::runArgs({ "fs", "mkdir", Paths::toUtf8(projRoot), "assets/cli_dir" }) == 0);
	CHECK(std::filesystem::is_directory(projRoot / "assets/cli_dir"));

	session.closeProject();
	std::error_code ec;
	std::filesystem::remove_all(projRoot, ec);
}

TEST_CASE("M11 P2 Animation: TweenSystem (Easings, Sequence/Parallel, Loops, Destroy Cleanup, Lua) & KeyframeTimeline")
{
	// Verify easing endpoints across all EaseType variants
	for (int e = 0; e <= static_cast<int>(EaseType::BOUNCE_IN_OUT); ++e)
	{
		const EaseType et = static_cast<EaseType>(e);
		CHECK(evaluateEase(et, 0.0f) == doctest::Approx(0.0f).epsilon(0.005));
		CHECK(evaluateEase(et, 1.0f) == doctest::Approx(1.0f).epsilon(0.005));
	}

	Scene scene("TweenScene");
	TweenSystem tweens;
	const Entity ent = scene.createEntity("Hero");
	scene.registry().emplace<SpriteComponent>(ent);

	bool started = false;
	int loops = 0;
	bool seqDone = false;

	TweenSequenceSpec seq;
	TweenSequenceStep s1;
	s1.kind = TweenStepKind::PROPERTY;
	s1.spec.target = ent;
	s1.spec.property = TweenProperty::POSITION_XY;
	s1.spec.captureStartOnBegin = true;
	s1.spec.toValue = Vec4(100.0f, 50.0f, 0.0f, 0.0f);
	s1.spec.duration = 0.5f;
	s1.spec.ease = EaseType::LINEAR;
	s1.spec.onStart = [&]() { started = true; };

	TweenSequenceStep par;
	par.kind = TweenStepKind::PARALLEL_GROUP;
	TweenSequenceStep p1;
	p1.kind = TweenStepKind::PROPERTY;
	p1.spec.target = ent;
	p1.spec.property = TweenProperty::SCALE_XY;
	p1.spec.captureStartOnBegin = true;
	p1.spec.toValue = Vec4(2.0f, 3.0f, 0.0f, 0.0f);
	p1.spec.duration = 0.5f;
	p1.spec.ease = EaseType::LINEAR;
	TweenSequenceStep p2;
	p2.kind = TweenStepKind::PROPERTY;
	p2.spec.target = ent;
	p2.spec.property = TweenProperty::SPRITE_ALPHA;
	p2.spec.captureStartOnBegin = true;
	p2.spec.toValue = Vec4(0.25f, 0.0f, 0.0f, 0.0f);
	p2.spec.duration = 0.5f;
	p2.spec.ease = EaseType::LINEAR;
	par.parallelSteps = { p1, p2 };

	TweenSequenceStep cb;
	cb.kind = TweenStepKind::CALLBACK;
	cb.spec.onComplete = [&]() { loops++; };

	seq.steps = { s1, par, cb };
	seq.onComplete = [&]() { seqDone = true; };

	const TweenHandle h = tweens.startSequence(seq);
	CHECK(tweens.isAlive(h));
	tweens.update(scene, 0.25f);
	CHECK(started);
	CHECK(scene.registry().get<Transform2DComponent>(ent).position.x == doctest::Approx(50.0f));
	tweens.update(scene, 0.30f);
	CHECK(scene.registry().get<Transform2DComponent>(ent).position.x == doctest::Approx(100.0f));
	tweens.update(scene, 0.55f);
	CHECK(seqDone);
	CHECK(loops == 1);
	CHECK(scene.registry().get<Transform2DComponent>(ent).scale.x == doctest::Approx(2.0f));
	CHECK(scene.registry().get<SpriteComponent>(ent).tint.a == doctest::Approx(0.25f));

	// Ping-pong & entity destruction auto-cleanup
	const Entity tempEnt = scene.createEntity("Ephemeral");
	TweenSpec ppSpec;
	ppSpec.target = tempEnt;
	ppSpec.property = TweenProperty::POSITION_XY;
	ppSpec.ease = EaseType::LINEAR;
	ppSpec.fromValue = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	ppSpec.toValue = Vec4(20.0f, 0.0f, 0.0f, 0.0f);
	ppSpec.duration = 0.2f;
	ppSpec.loopMode = TweenLoopMode::PING_PONG;
	ppSpec.loopCount = 2;
	const TweenHandle h2 = tweens.start(ppSpec);
	tweens.update(scene, 0.2f);
	tweens.update(scene, 0.1f);
	CHECK(scene.registry().get<Transform2DComponent>(tempEnt).position.x == doctest::Approx(10.0f));

	scene.destroyEntity(tempEnt);
	tweens.update(scene, 0.05f);
	CHECK_FALSE(tweens.isAlive(h2));

	// KeyframeTimeline interpolation & JSON round-trip
	KeyframeClipData clip;
	clip.name = "MoveClip";
	clip.duration = 2.0f;
	KeyframeTrack tr;
	tr.property = TimelineTrackProperty::POSITION_X;
	tr.keyframes = {
		{ 0.0f, 10.0f,  KeyframeInterp::LINEAR, 0.0f, 0.0f },
		{ 1.0f, 110.0f, KeyframeInterp::STEP,   0.0f, 0.0f },
		{ 2.0f, 200.0f, KeyframeInterp::LINEAR, 0.0f, 0.0f }
	};
	clip.tracks.push_back(tr);
	const std::string clipJson = clip.toJsonString();
	KeyframeClipData parsedClip;
	REQUIRE(parsedClip.fromJsonString(clipJson));
	CHECK(parsedClip.tracks.size() == 1);
	CHECK(parsedClip.tracks[0].evaluate(0.5f) == doctest::Approx(60.0f));
	CHECK(parsedClip.tracks[0].evaluate(1.5f) == doctest::Approx(110.0f)); // STEP holds previous key

	const Entity tlEnt = scene.createEntity("TimelineEnt");
	auto &tp = scene.registry().emplace<TimelinePlayerComponent>(tlEnt);
	tp.inlineClipJson = clipJson;
	tp.playing = true;
	KeyframeTimelineSystem::update(scene, nullptr, nullptr, 0.5f);
	CHECK(scene.registry().get<Transform2DComponent>(tlEnt).position.x == doctest::Approx(60.0f));

	// Lua verya.tween.* integration
	LuaEngine lua;
	REQUIRE(lua.initialize());
	VFS emptyVfs;
	AssetDatabase emptyDb;
	Input input;
	PhysicsWorld2D phys;
	AudioEngine audio;
	ParticleSystem parts;
	Time tm;
	lua.bindSubsystems(&scene, &emptyVfs, &emptyDb, &input, &phys, &audio, &parts, &tm, &tweens, nullptr);

	const Entity luaEnt = scene.createEntity("LuaTweenTarget");
	const std::string luaCode =
	    "local e = " + std::to_string(luaEnt.raw()) + "\n" "verya.tween.sequence()\n" "  :moveTo(e, 40, 80, 0.2, 'Linear')\n" "  :onComplete(function() _G.TWEEN_DONE = true end)\n" "  :play()\n";
	REQUIRE(lua.executeString(luaCode, "tween_test.lua"));
	tweens.update(scene, 0.25f);
	CHECK(scene.registry().get<Transform2DComponent>(luaEnt).position.x == doctest::Approx(40.0f));
	CHECK(scene.registry().get<Transform2DComponent>(luaEnt).position.y == doctest::Approx(80.0f));
}

TEST_CASE("M11 P3 VideoPlayer (FFmpeg): DirectoryMount & ArchiveMount (.vpak) Async Decode, Seek, Loop, Error Handling & GPU Upload")
{
	const std::filesystem::path workDir = makeTempDir("video");
	const std::filesystem::path aviDiskPath = workDir / "assets/videos/sample.avi";
	const std::filesystem::path pakPath = workDir / "game.vpak";
	std::error_code ec;
	std::filesystem::create_directories(aviDiskPath.parent_path(), ec);

	// Generate a real MJPEG AVI using Verya's VideoRecorder (64x64, 15 frames @ 15fps = 1.0s)
	{
		VideoRecorder rec;
		REQUIRE(rec.start(Paths::toUtf8(aviDiskPath), 64, 64, 15, RecordingFormat::MJPEG_AVI));
		std::vector<uint8> framePixels(64 * 64 * 4, 255);
		for (int f = 0; f < 15; ++f)
		{
			const uint8 c = static_cast<uint8>(30 + f * 14);
			for (size_t i = 0; i < framePixels.size(); i += 4)
			{
				framePixels[i + 0] = c;
				framePixels[i + 1] = 80;
				framePixels[i + 2] = 220;
				framePixels[i + 3] = 255;
			}
			rec.pushFrameRGBA8(framePixels.data(), 64, 64);
		}
		rec.stop();
	}

	// Verify DirectoryMount playback & decode
	VFS dirVfs;
	dirVfs.mount(std::make_unique<DirectoryMount>(Paths::toUtf8(workDir)));

	{
		VideoPlayer vp;
		// Missing & corrupt files must degrade cleanly without crashing
		CHECK_FALSE(vp.openFromVFS(dirVfs, "assets/videos/does_not_exist.mp4"));
		CHECK_FALSE(vp.lastError().empty());
		const std::vector<uint8> junk = { 1, 2, 3, 4, 5 };
		CHECK_FALSE(vp.openFromMemory(junk, "corrupt.mp4"));
		CHECK_FALSE(vp.lastError().empty());

		REQUIRE(vp.openFromVFS(dirVfs, "assets/videos/sample.avi"));
		CHECK(vp.isLoaded());
		CHECK(vp.width() == 64);
		CHECK(vp.height() == 64);
		CHECK(vp.duration() > 0.5);

		bool completed = false;
		vp.setOnComplete([&]() { completed = true; });
		vp.setLoop(false);
		vp.setVolume(0.75f);
		vp.play();
		CHECK(vp.isPlaying());

		// Give background FFmpeg thread a moment to decode frames, then advance playback
		for (int step = 0; step < 30; ++step)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			vp.update(0.05f);
		}
		CHECK(completed);
		CHECK(vp.isFinished());

		std::vector<uint8> outRgba;
		uint32 ow = 0;
		uint32 oh = 0;
		REQUIRE(vp.copyCurrentFrameRGBA8(outRgba, ow, oh));
		CHECK(ow == 64);
		CHECK(oh == 64);
		CHECK(outRgba.size() == 64u * 64u * 4u);

		vp.setLoop(true);
		vp.seek(0.1);
		vp.play();
		CHECK(vp.isLooping());
		vp.pause();
		CHECK(vp.isPaused());
		vp.stop();
		CHECK_FALSE(vp.isPlaying());
	}

	// Verify ArchiveMount (.vpak) playback & Lua verya.video.* + GPU upload
	std::vector<uint8> diskBytes;
	REQUIRE(dirVfs.readBytes("assets/videos/sample.avi", diskBytes));
	PakBuildInput pbi;
	pbi.uuid = UUID::generate();
	pbi.virtualPath = "assets/videos/sample.avi";
	pbi.bytes = diskBytes;
	REQUIRE(PakArchive::writeArchive(Paths::toUtf8(pakPath), { pbi }));

	VFS pakVfs;
	auto arc = std::make_unique<ArchiveMount>();
	REQUIRE(arc->open(Paths::toUtf8(pakPath)));
	pakVfs.mount(std::move(arc));

	VideoSystem videoSys;
	Scene vidScene("VidScene");
	AssetDatabase vidDb;
	vidDb.indexFromVFS(pakVfs);
	AudioEngine audio;
	audio.initialize(&pakVfs);

	LuaEngine lua;
	REQUIRE(lua.initialize());
	Input input;
	PhysicsWorld2D phys;
	ParticleSystem parts;
	Time tm;
	TweenSystem tw;
	lua.bindSubsystems(&vidScene, &pakVfs, &vidDb, &input, &phys, &audio, &parts, &tm, &tw, &videoSys);

	REQUIRE(lua.executeString(
	    "local h = verya.video.play('assets/videos/sample.avi', false, 0.8)\n" "assert(h > 0)\n" "assert(verya.video.isPlaying(h))\n" "assert(verya.video.getDuration(h) > 0.5)\n" "verya.video.pause(h)\n" "assert(not verya.video.isPlaying(h))\n" "verya.video.resume(h)\n" "verya.video.seek(h, 0.2)\n" "_G.VID_HANDLE = h\n",
	    "video_test.lua"));

	VulkanContext rhi;
	VulkanContextDesc rhiDesc;
	rhiDesc.appName = "VeryaM11VideoTest";
	rhiDesc.headless = true;
	rhiDesc.enableValidation = true;
	if (rhi.initialize(rhiDesc) || !requireGpuOrWarn("M11 Video GPU"))
	{
		REQUIRE(rhi.device() != nullptr);
		{
			const Entity ve = vidScene.createEntity("Cutscene");
			auto &vc = vidScene.registry().emplace<VideoPlayerComponent>(ve);
			vc.video.pathHint = "assets/videos/sample.avi";
			vc.fullscreen = true;

			for (int i = 0; i < 10; ++i)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
				videoSys.update(vidScene, pakVfs, vidDb, &audio, 0.03f);
			}
			Renderer2D renderer;
			renderer.initialize(rhi.device(), rhi.commandList());
			Camera2D cam(128, 128);
			auto *cmd = rhi.commandList();
			videoSys.uploadAndSubmit(vidScene, rhi.device(), cmd, renderer, cam, false);
			rhi.waitIdle();
			videoSys.clear();
			renderer.shutdown();
			rhi.shutdown();
		}
	}

	videoSys.clear();
	lua.shutdown();
	audio.shutdown();
	std::filesystem::remove_all(workDir, ec);
}

TEST_CASE("M11 Static FFmpeg Export: Exported game contains zero FFmpeg DLLs")
{
	const std::filesystem::path projRoot = makeTempDir("static_export_proj");
	const std::filesystem::path distDir = makeTempDir("static_export_dist");
	{
		EditorSession session;
		REQUIRE(session.createProject(Paths::toUtf8(projRoot), "StaticExportTest"));
		REQUIRE(session.saveScene());
		session.closeProject();
	}

	ExportConfig cfg;
	cfg.projectDir = Paths::toUtf8(projRoot);
	cfg.outputDir = Paths::toUtf8(distDir);
	cfg.executableName = "StaticTestGame";
	const ExportResult exp = GameExporter::exportProject(cfg);
	REQUIRE_MESSAGE(exp.success, exp.errorMessage);
	CHECK(std::filesystem::exists(Paths::fromUtf8(exp.executablePath)));
	CHECK(std::filesystem::exists(Paths::fromUtf8(exp.pakPath)));
	CHECK(std::filesystem::exists(Paths::fromUtf8(exp.configPath)));

	size_t dllCount = 0;
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(distDir, ec))
	{
		if (entry.is_regular_file(ec) && entry.path().extension() == ".dll")
			++dllCount;
	}
	CHECK(dllCount == 0);

	std::filesystem::remove_all(projRoot, ec);
	std::filesystem::remove_all(distDir, ec);
}
