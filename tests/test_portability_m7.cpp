#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/assets/AssetDatabase.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/Time.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/export/GameExporter.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/platform/Paths.h>
#include <verya/rhi/ShaderCompiler.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/scripting/LuaEngine.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
	#include <windows.h>
#endif

namespace {

int launchProcessWithCwd(const std::filesystem::path &exePath, const std::wstring &args, const std::filesystem::path &cwd)
{
#ifdef _WIN32
	std::wstring cmdLine = L"\"" + exePath.wstring() + L"\"";
	if (!args.empty())
		cmdLine += L" " + args;

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(
	        exePath.c_str(),
	        cmdLine.data(),
	        nullptr,
	        nullptr,
	        FALSE,
	        CREATE_NO_WINDOW,
	        nullptr,
	        cwd.empty() ? nullptr : cwd.c_str(),
	        &si,
	        &pi))
	{
		return -1;
	}

	WaitForSingleObject(pi.hProcess, 60000);
	DWORD exitCode = 1;
	GetExitCodeProcess(pi.hProcess, &exitCode);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return static_cast<int>(exitCode);
#else
	(void)cwd;
	const std::string cmd = "\"" + verya::Paths::toUtf8(exePath) + "\"";
	return std::system(cmd.c_str());
#endif
}

bool binaryContainsAscii(const std::filesystem::path &filePath, const std::string &needle)
{
	std::ifstream in(filePath, std::ios::in | std::ios::binary | std::ios::ate);
	if (!in.is_open())
		return false;
	const std::streamsize sz = in.tellg();
	in.seekg(0, std::ios::beg);
	if (sz <= 0)
		return false;
	std::string data(static_cast<size_t>(sz), '\0');
	in.read(data.data(), sz);
	return data.find(needle) != std::string::npos;
}

} // namespace

TEST_CASE("[M7][A1] Embedded SPIR-V shaders load with zero disk/source dependency")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = true;
	if (!verya_test::requireGpuOrSkip(rhi, desc, "EmbeddedShaderLoadingTest"))
		return;

	{
		verya::Renderer2D renderer;
		verya::Shadow2DSystem shadowSys;
		verya::Lighting2DPass lightingPass;
		verya::PostProcessPass postProcessPass;
		verya::TextRenderer textRenderer;

		CHECK(renderer.initialize(rhi.device(), rhi.commandList(), ""));
		CHECK(shadowSys.initialize(rhi.device(), ""));
		CHECK(lightingPass.initialize(rhi.device(), rhi.commandList(), ""));
		CHECK(postProcessPass.initialize(rhi.device(), rhi.commandList(), ""));
		CHECK(textRenderer.initialize(rhi.device(), ""));

		textRenderer.shutdown();
		postProcessPass.shutdown();
		lightingPass.shutdown();
		shadowSys.shutdown();
		renderer.shutdown();
	}

	CHECK(rhi.validationErrorCount() == 0);
	rhi.shutdown();

	const std::string runtimeExe = verya::GameExporter::locateRuntimeExecutable();
	if (!runtimeExe.empty())
	{
		CHECK_FALSE(binaryContainsAscii(verya::Paths::fromUtf8(runtimeExe), std::string(VERYA_SOURCE_DIR)));
	}
}

TEST_CASE("[M7][A2] Portable Paths executableDir, userDataDir, UTF-8 roundtrip")
{
	const std::filesystem::path exe = verya::Paths::executablePath();
	CHECK_FALSE(exe.empty());
	CHECK(std::filesystem::exists(exe));
	CHECK(verya::Paths::executableDir() == exe.parent_path());

	const std::string utf8Sample = "测试 路径/Verya Game";
	const std::filesystem::path wideP = verya::Paths::fromUtf8(utf8Sample);
	CHECK(verya::Paths::toUtf8(wideP) == utf8Sample);

	const std::filesystem::path udata = verya::Paths::userDataDir("VeryaM7TestApp");
	CHECK(std::filesystem::exists(udata));
	const std::filesystem::path ldir = verya::Paths::logsDir("VeryaM7TestApp");
	CHECK(std::filesystem::exists(ldir));
}

TEST_CASE("[M7][A3] Deferred PhysicsWorld2D contact queue safely dispatches Lua onTriggerEnter/Exit & onCollisionEnter even on entity destruction")
{
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "verya_m7_physics_lua";
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir / "scripts", ec);

	{
		std::ofstream f(dir / "scripts/mover.lua");
		f << "enters = 0\n"
		  << "exits = 0\n"
		  << "trig_enters = 0\n"
		  << "trig_exits = 0\n"
		  << "function onCollisionEnter(other)\n"
		  << "  enters = enters + 1\n"
		  << "end\n"
		  << "function onCollisionExit(other)\n"
		  << "  exits = exits + 1\n"
		  << "end\n"
		  << "function onTriggerEnter(other)\n"
		  << "  trig_enters = trig_enters + 1\n"
		  << "  verya.entity.destroy(other)\n" // safe because queue flushes outside b2World::Step!
		  << "end\n"
		  << "function onTriggerExit(other)\n"
		  << "  trig_exits = trig_exits + 1\n"
		  << "end\n";
	}

	verya::VFS vfs;
	vfs.mount(std::make_unique<verya::DirectoryMount>(dir.string()));
	verya::AssetDatabase db;
	db.scanDirectory(dir.string());

	verya::Scene scene("ContactScene");
	const verya::Entity mover = scene.createEntity("Mover");
	{
		auto &tr = scene.registry().emplace<verya::Transform2DComponent>(mover);
		tr.position = verya::Vec2(-40.0f, 0.0f);
		auto &rb = scene.registry().emplace<verya::RigidBody2DComponent>(mover);
		rb.bodyType = verya::BodyType2D::DYNAMIC;
		rb.fixedRotation = true;
		auto &col = scene.registry().emplace<verya::Collider2DComponent>(mover);
		col.shape = verya::ColliderShape2D::BOX;
		col.halfExtents = verya::Vec2(16.0f, 16.0f);
		scene.registry().emplace<verya::ScriptComponent>(mover).script.pathHint = "scripts/mover.lua";
	}

	const verya::Entity sensorZone = scene.createEntity("SensorZone");
	{
		auto &tr = scene.registry().emplace<verya::Transform2DComponent>(sensorZone);
		tr.position = verya::Vec2(0.0f, 0.0f);
		scene.registry().emplace<verya::RigidBody2DComponent>(sensorZone).bodyType = verya::BodyType2D::STATIC;
		auto &col = scene.registry().emplace<verya::Collider2DComponent>(sensorZone);
		col.shape = verya::ColliderShape2D::BOX;
		col.halfExtents = verya::Vec2(20.0f, 20.0f);
		col.isSensor = true;
	}

	verya::Input input;
	verya::PhysicsWorld2D physics;
	verya::AudioEngine audio;
	audio.initialize(&vfs);
	verya::ParticleSystem particles;
	verya::Time clock;
	verya::LuaEngine lua;
	REQUIRE(lua.initialize());
	lua.bindSubsystems(&scene, &vfs, &db, &input, &physics, &audio, &particles, &clock);
	physics.setContactCallback([&](const verya::PhysicsContactEvent &ev) {
		if (scene.registry().isAlive(ev.entityA))
			lua.dispatchCollision(ev.entityA, ev.entityB, ev.isSensor, ev.began);
		if (scene.registry().isAlive(ev.entityB))
			lua.dispatchCollision(ev.entityB, ev.entityA, ev.isSensor, ev.began);
	});
	lua.startSceneScripts();

	// Drive mover into the sensor zone
	physics.step(scene, 1.0f / 60.0f);
	physics.setLinearVelocity(mover, verya::Vec2(400.0f, 0.0f));
	for (int i = 0; i < 20; ++i)
	{
		physics.step(scene, 1.0f / 60.0f);
		lua.update(1.0f / 60.0f);
	}

	CHECK(lua.errors().empty());
	// Destruction inside deferred callback succeeded without Box2D assertion/crash!
	CHECK_FALSE(scene.registry().isAlive(sensorZone));

	lua.shutdown();
	audio.shutdown();
	std::filesystem::remove_all(dir, ec);
}

TEST_CASE("[M7][A6] FixedStepRunner caps max steps per frame and exposes interpolation alpha")
{
	verya::FixedStepRunner runner(1.0f / 60.0f, 3);
	int totalSteps = 0;
	// Huge 1.0s spike -> capped cleanly at 3 steps and leftover dropped
	const uint32_t s = runner.advance(1.0f, [&](float fdt) {
		CHECK(fdt == doctest::Approx(1.0f / 60.0f));
		++totalSteps;
	});
	CHECK(s == 3);
	CHECK(totalSteps == 3);
	CHECK(runner.interpolationAlpha() == doctest::Approx(0.0f));

	// Small 0.025s dt -> 1 step and remainder 0.00833s -> alpha ~0.5
	const uint32_t s2 = runner.advance(0.025f, [&](float) { ++totalSteps; });
	CHECK(s2 == 1);
	CHECK(totalSteps == 4);
	CHECK(runner.interpolationAlpha() > 0.45f);
	CHECK(runner.interpolationAlpha() < 0.55f);
}

TEST_CASE("[M7][A4/A5] Exporter cleans unwanted files, rejects missing assets, ensures deterministic pak, and Runtime rejects corrupt config")
{
	const std::filesystem::path proj = std::filesystem::temp_directory_path() / "verya_m7_exp_proj";
	const std::filesystem::path dist1 = std::filesystem::temp_directory_path() / "verya_m7_exp_dist1";
	const std::filesystem::path dist2 = std::filesystem::temp_directory_path() / "verya_m7_exp_dist2";
	std::error_code ec;
	std::filesystem::remove_all(proj, ec);
	std::filesystem::remove_all(dist1, ec);
	std::filesystem::remove_all(dist2, ec);
	std::filesystem::create_directories(proj / "assets", ec);
	std::filesystem::create_directories(proj / "scenes", ec);
	std::filesystem::create_directories(proj / ".git", ec);
	std::filesystem::create_directories(proj / "logs", ec);

	{
		std::ofstream f(proj / ".git/secret.txt");
		f << "never_pack_me";
	}
	{
		std::ofstream f(proj / "logs/old.log");
		f << "never_pack_logs";
	}
	{
		std::ofstream f(proj / "assets/dummy.bin");
		f << "clean_asset";
	}
	{
		std::ofstream f(proj / "assets/sym.pdb");
		f << "pdb_bytes";
	}

	// Scene referencing a missing sprite texture -> export MUST fail
	verya::Scene badScene("BadScene");
	const verya::Entity badEnt = badScene.createEntity("BrokenSprite");
	badScene.registry().emplace<verya::SpriteComponent>(badEnt).texture.pathHint = "assets/does_not_exist.png";
	REQUIRE(verya::SceneSerializer::saveToFile(badScene, (proj / "scenes/main.vscene").string()));

	const std::string runtimeExe = verya::GameExporter::locateRuntimeExecutable();
	REQUIRE_FALSE(runtimeExe.empty());

	verya::ExportConfig cfg;
	cfg.projectDir = proj.string();
	cfg.outputDir = dist1.string();
	cfg.executableName = "M7ExportCheck";
	cfg.runtimeBinaryPath = runtimeExe;

	const verya::ExportResult badRes = verya::GameExporter::exportProject(cfg);
	CHECK_FALSE(badRes.success);
	CHECK(badRes.errorMessage.find("does_not_exist.png") != std::string::npos);

	// Fix scene -> export twice and compare deterministic pak bytes
	verya::Scene goodScene("GoodScene");
	goodScene.createEntity("MainCamera").isValid();
	const verya::Entity cam = goodScene.findByName("MainCamera");
	goodScene.registry().emplace<verya::Camera2DComponent>(cam);
	REQUIRE(verya::SceneSerializer::saveToFile(goodScene, (proj / "scenes/main.vscene").string()));

	const verya::ExportResult r1 = verya::GameExporter::exportProject(cfg);
	REQUIRE(r1.success);
	cfg.outputDir = dist2.string();
	const verya::ExportResult r2 = verya::GameExporter::exportProject(cfg);
	REQUIRE(r2.success);

	verya::PakArchive pak;
	REQUIRE(pak.open(r1.pakPath));
	CHECK_FALSE(pak.contains(".git/secret.txt"));
	CHECK_FALSE(pak.contains("logs/old.log"));
	CHECK_FALSE(pak.contains("assets/sym.pdb"));
	CHECK(pak.contains("assets/dummy.bin"));
	pak.close();

	// Identical pak bytes across runs
	auto readAll = [](const std::string &p) {
		std::ifstream in(p, std::ios::in | std::ios::binary | std::ios::ate);
		std::vector<char> b(static_cast<size_t>(in.tellg()));
		in.seekg(0, std::ios::beg);
		in.read(b.data(), static_cast<std::streamsize>(b.size()));
		return b;
	};
	CHECK(readAll(r1.pakPath) == readAll(r2.pakPath));

	// Corrupt verya_game.json -> runtime exits non-zero cleanly
	{
		std::ofstream corrupt(r1.configPath, std::ios::out | std::ios::binary);
		corrupt << "{ invalid json !!!";
	}
	const int corruptExit = launchProcessWithCwd(verya::Paths::fromUtf8(r1.executablePath), L"--smoke-frames 3", dist1);
	CHECK(corruptExit != 0);

	std::filesystem::remove_all(proj, ec);
	std::filesystem::remove_all(dist1, ec);
	std::filesystem::remove_all(dist2, ec);
}

TEST_CASE("[M7][A1/A2] Portable standalone DontStarveProto runs from System32 inside Unicode/space directory with zero source-tree dependency")
{
	verya::VulkanContext probeRhi;
	verya::VulkanContextDesc probeDesc;
	probeDesc.headless = true;
	probeDesc.enableValidation = false;
	if (!verya_test::requireGpuOrSkip(probeRhi, probeDesc, "PortableUnicodeSystem32RunTest"))
		return;
	probeRhi.shutdown();

	const std::filesystem::path projDir = std::filesystem::temp_directory_path() / "verya_m7_ds_proj";
	const std::filesystem::path cleanRoot = verya::Paths::fromUtf8((std::filesystem::temp_directory_path().string()) + "/Verya 测试路径 Space");
	const std::filesystem::path shotPath = cleanRoot / L"便携 截图.png";
	std::error_code ec;
	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(cleanRoot, ec);
	std::filesystem::create_directories(projDir, ec);

	_putenv_s("VERYA_DS_EXPORT_DIR", verya::Paths::toUtf8(cleanRoot).c_str());
	const std::string builderScript = std::string(VERYA_SOURCE_DIR) + "/samples/dont_starve_proto/build_prototype.lua";
	REQUIRE(verya::CliRunner::runArgs({ "script", projDir.string(), builderScript }) == 0);

	const std::filesystem::path exePath = cleanRoot / L"DontStarveProto.exe";
	REQUIRE(std::filesystem::exists(exePath));
	CHECK_FALSE(binaryContainsAscii(exePath, std::string(VERYA_SOURCE_DIR)));

	const std::filesystem::path sys32(L"C:\\Windows\\System32");
	const std::wstring args = L"--smoke-frames 8 --screenshot \"" + shotPath.wstring() + L"\"";
	const int exitCode = launchProcessWithCwd(exePath, args, std::filesystem::exists(sys32, ec) ? sys32 : cleanRoot);
	CHECK(exitCode == 0);
	CHECK(std::filesystem::exists(shotPath));
	if (std::filesystem::exists(shotPath, ec))
		CHECK(std::filesystem::file_size(shotPath, ec) > 10000);

	std::filesystem::remove_all(projDir, ec);
	std::filesystem::remove_all(cleanRoot, ec);
}
