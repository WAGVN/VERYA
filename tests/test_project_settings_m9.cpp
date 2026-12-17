#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/core/Localization.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/editor/EditorSession.h>
#include <verya/editor/EditorSettings.h>
#include <verya/editor/FileDialog.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <objbase.h>
#endif

namespace {

struct ScopedTempDir
{
	std::filesystem::path path;
	explicit ScopedTempDir(const char *name)
	{
		path = std::filesystem::temp_directory_path() / name;
		std::error_code ec;
		std::filesystem::remove_all(path, ec);
		std::filesystem::create_directories(path, ec);
	}
	~ScopedTempDir()
	{
		std::error_code ec;
		std::filesystem::remove_all(path, ec);
	}
};

void writeDummyFile(const std::filesystem::path &filePath, const std::string &contents = "dummy")
{
	std::error_code ec;
	std::filesystem::create_directories(filePath.parent_path(), ec);
	std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
	out << contents;
}

}

TEST_CASE("EditorSettings persistence, fallback, and recent project management")
{
	ScopedTempDir temp("verya_m9_settings_test");
	const std::filesystem::path settingsFile = temp.path / "editor_settings.json";

	verya::EditorSettings settings;
	CHECK(settings.data().language == "en");
	CHECK(settings.data().followSystemDpi == true);
	CHECK(settings.data().uiScale == doctest::Approx(1.0f));
	CHECK(settings.data().showViewportGrid == true);
	CHECK(settings.data().theme == verya::EditorTheme::DARK_SLATE);
	CHECK(settings.data().defaultExportDir == "dist");

	// Populate settings and save roundtrip
	settings.data().language = "zh-CN";
	settings.data().followSystemDpi = false;
	settings.data().uiScale = 1.5f;
	settings.data().showViewportGrid = false;
	settings.data().theme = verya::EditorTheme::LIGHT_STUDIO;
	settings.data().defaultProjectDir = (temp.path / "Projects").string();
	settings.data().defaultExportDir = (temp.path / "Exports").string();

	// Create one valid project and one stale directory
	const std::filesystem::path validProj = temp.path / "ValidProj";
	verya::EditorSession projMaker;
	REQUIRE(projMaker.createProject(validProj.string(), "ValidProj"));
	const std::filesystem::path staleProj = temp.path / "MissingProj";

	settings.recordRecentProject("StaleProj", staleProj.string());
	settings.recordRecentProject("ValidProj", validProj.string());
	// Recording ValidProj again moves it to front cleanly without duplicating
	settings.recordRecentProject("ValidProjRenamed", validProj.string());
	REQUIRE(settings.data().recentProjects.size() == 2);
	CHECK(settings.data().recentProjects[0].name == "ValidProjRenamed");

	// Record > MAX_RECENT_PROJECTS entries and verify cap
	for (size_t i = 0; i < verya::EditorSettings::MAX_RECENT_PROJECTS + 4; ++i)
	{
		settings.recordRecentProject("Extra" + std::to_string(i), (temp.path / ("Extra_" + std::to_string(i))).string());
	}
	CHECK(settings.data().recentProjects.size() == verya::EditorSettings::MAX_RECENT_PROJECTS);

	REQUIRE(settings.save(settingsFile));

	verya::EditorSettings reloaded;
	REQUIRE(reloaded.load(settingsFile));
	CHECK(reloaded.data().language == "zh-CN");
	CHECK(reloaded.data().followSystemDpi == false);
	CHECK(reloaded.data().uiScale == doctest::Approx(1.5f));
	CHECK(reloaded.data().showViewportGrid == false);
	CHECK(reloaded.data().theme == verya::EditorTheme::LIGHT_STUDIO);
	CHECK(reloaded.data().defaultProjectDir == (temp.path / "Projects").string());
	CHECK(reloaded.data().defaultExportDir == (temp.path / "Exports").string());
	CHECK(reloaded.data().recentProjects.size() == verya::EditorSettings::MAX_RECENT_PROJECTS);

	// Re-record ValidProj and test prune / remove / clear
	reloaded.recordRecentProject("ValidProj", validProj.string());
	reloaded.recordRecentProject("StaleProj", staleProj.string());
	CHECK(verya::EditorSettings::isProjectValid(validProj.string()));
	CHECK_FALSE(verya::EditorSettings::isProjectValid(staleProj.string()));
	CHECK(reloaded.pruneInvalidRecentProjects() >= 1);
	CHECK(verya::EditorSettings::isProjectValid(reloaded.data().recentProjects[0].path));
	CHECK(reloaded.removeRecentProject(validProj.string()));
	CHECK_FALSE(reloaded.removeRecentProject(validProj.string()));
	reloaded.clearRecentProjects();
	CHECK(reloaded.data().recentProjects.empty());

	// Corrupt JSON falls back cleanly to defaults without crashing
	writeDummyFile(settingsFile, "{ not valid json !!!");
	verya::EditorSettings corruptReload;
	CHECK_FALSE(corruptReload.load(settingsFile));
	CHECK(corruptReload.data().language == "en");
	CHECK(corruptReload.data().theme == verya::EditorTheme::DARK_SLATE);
	CHECK(corruptReload.data().uiScale == doctest::Approx(1.0f));

	// Reset preferences preserves recent history
	corruptReload.recordRecentProject("ValidProj", validProj.string());
	corruptReload.data().theme = verya::EditorTheme::MIDNIGHT_BLUE;
	corruptReload.data().uiScale = 1.75f;
	corruptReload.resetPreferences();
	CHECK(corruptReload.data().theme == verya::EditorTheme::DARK_SLATE);
	CHECK(corruptReload.data().uiScale == doctest::Approx(1.0f));
	CHECK(corruptReload.data().recentProjects.size() == 1);
}

TEST_CASE("FileDialog headless silent cancellation, test overrides, and filter helpers")
{
	verya::FileDialog::setHeadlessMode(true);
	CHECK(verya::FileDialog::isHeadlessMode());

	// Headless bypass returns cancelled silently
	const auto cancelledOpen = verya::FileDialog::openFile("Open", verya::FileDialog::assetImportFilters(false));
	CHECK_FALSE(cancelledOpen.accepted);
	CHECK(cancelledOpen.path.empty());

	const auto cancelledSave = verya::FileDialog::saveFile("Save", verya::FileDialog::sceneFilters(true), "level.vscene");
	CHECK_FALSE(cancelledSave.accepted);

	const auto cancelledFolder = verya::FileDialog::selectFolder("Select Folder");
	CHECK_FALSE(cancelledFolder.accepted);

	// Test override intercepts dialog invocations cleanly
	verya::FileDialog::setTestOverride([](verya::FileDialogKind kind,
	                                      const std::string &title,
	                                      const std::vector<verya::FileFilter> &filters,
	                                      const std::string &defaultName,
	                                      const std::string &initialDir) -> verya::FileDialogResult {
		(void)title;
		(void)filters;
		(void)initialDir;
		verya::FileDialogResult res;
		res.accepted = true;
		if (kind == verya::FileDialogKind::OPEN_FILE)
			res.path = "C:/fake/sprite.png";
		else if (kind == verya::FileDialogKind::SAVE_FILE)
			res.path = "C:/fake/" + defaultName;
		else
			res.path = "C:/fake/folder";
		return res;
	});

	CHECK(verya::FileDialog::openFile("Pick", verya::FileDialog::assetImportFilters(false)).path == "C:/fake/sprite.png");
	CHECK(verya::FileDialog::saveFile("Save", verya::FileDialog::sceneFilters(false), "boss.vscene").path == "C:/fake/boss.vscene");
	CHECK(verya::FileDialog::selectFolder("Dir").path == "C:/fake/folder");

	verya::FileDialog::setTestOverride({});
	verya::FileDialog::setHeadlessMode(false);

	// Filters cover EN and ZH variants
	const auto assetEn = verya::FileDialog::assetImportFilters(false);
	const auto assetZh = verya::FileDialog::assetImportFilters(true);
	CHECK(assetEn.size() >= 5);
	CHECK(assetZh.size() == assetEn.size());
	CHECK(verya::FileDialog::sceneFilters(false).size() == 2);
	CHECK(verya::FileDialog::sceneFilters(true).size() == 2);

	// Verify native COM STA file dialog readiness even from an MTA thread
	CHECK(verya::FileDialog::verifyNativeComReady());
#ifdef _WIN32
	bool mtaReady = false;
	std::thread mtaThread([&]() {
		const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		mtaReady = verya::FileDialog::verifyNativeComReady();
		if (SUCCEEDED(hr))
			CoUninitialize();
	});
	mtaThread.join();
	CHECK(mtaReady);
#endif
}

TEST_CASE("EditorSession unsaved state tracking, asset import, asset rename, and scene rename")
{
	ScopedTempDir temp("verya_m9_session_test");
	const std::filesystem::path projDir = temp.path / "GameProj";
	const std::filesystem::path sourceDir = temp.path / "ExternalAssets";

	// Importing without an open project fails cleanly with message
	verya::EditorSession session;
	CHECK_FALSE(session.hasProject());
	CHECK_FALSE(session.hasUnsavedChanges());
	const auto noProjImport = session.importAsset((sourceDir / "hero.png").string());
	CHECK_FALSE(noProjImport.success);
	CHECK_FALSE(noProjImport.errorMessage.empty());

	REQUIRE(session.createProject(projDir.string(), "GameProj"));
	CHECK(session.hasProject());
	CHECK_FALSE(session.hasUnsavedChanges());

	// Entity command marks dirty, saveScene clears, undo marks dirty again, redo/save syncs cleanly
	const verya::Entity e = session.createEntity("Player");
	REQUIRE(e.isValid());
	CHECK(session.hasUnsavedChanges());
	REQUIRE(session.saveScene());
	CHECK_FALSE(session.hasUnsavedChanges());

	CHECK(session.setComponent(e, "Transform2D", nlohmann::json{
	                                                 { "position", { 12.0f, 34.0f } }
    }));
	CHECK(session.hasUnsavedChanges());
	CHECK(session.undo());
	CHECK_FALSE(session.hasUnsavedChanges());
	CHECK(session.redo());
	CHECK(session.hasUnsavedChanges());
	REQUIRE(session.saveScene());
	CHECK_FALSE(session.hasUnsavedChanges());

	// Create dummy assets for auto-classification & collision testing
	const std::filesystem::path srcPng = sourceDir / "hero.png";
	const std::filesystem::path srcWav = sourceDir / "jump.wav";
	const std::filesystem::path srcLua = sourceDir / "player.lua";
	writeDummyFile(srcPng, "PNGDATA");
	writeDummyFile(srcWav, "WAVDATA");
	writeDummyFile(srcLua, "return {}");

	const auto impImg1 = session.importAsset(srcPng.string());
	REQUIRE(impImg1.success);
	CHECK(impImg1.virtualPath == "assets/textures/hero.png");
	CHECK(std::filesystem::exists(projDir / "assets/textures/hero.png"));
	CHECK(std::filesystem::exists(projDir / "assets/textures/hero.png.meta"));

	// Second import of same filename auto-numbers _1 without overwriting
	writeDummyFile(srcPng, "PNGDATA_V2");
	const auto impImg2 = session.importAsset(srcPng.string());
	REQUIRE(impImg2.success);
	CHECK(impImg2.virtualPath == "assets/textures/hero_1.png");

	const auto impImg3 = session.importAsset(srcPng.string());
	REQUIRE(impImg3.success);
	CHECK(impImg3.virtualPath == "assets/textures/hero_2.png");

	// Audio & Script classification
	const auto impAud = session.importAsset(srcWav.string());
	REQUIRE(impAud.success);
	CHECK(impAud.virtualPath == "assets/audio/jump.wav");

	const auto impLua = session.importAsset(srcLua.string());
	REQUIRE(impLua.success);
	CHECK(impLua.virtualPath == "scripts/player.lua");

	// Undo/redo asset import removes and restores imported asset + .meta
	CHECK(session.undo());
	CHECK_FALSE(std::filesystem::exists(projDir / "scripts/player.lua"));
	CHECK(session.redo());
	CHECK(std::filesystem::exists(projDir / "scripts/player.lua"));

	// Capture .meta UUID before rename
	const verya::AssetRecord *beforeRec = session.assetDb().findByPath("assets/textures/hero.png");
	REQUIRE(beforeRec != nullptr);
	const verya::UUID originalUuid = beforeRec->uuid;

	// Reject traversal & collisions cleanly
	CHECK_FALSE(session.renameAsset("assets/textures/hero.png", "../escape.png").success);
	CHECK_FALSE(session.renameAsset("assets/textures/hero.png", "bad:name.png").success);
	CHECK_FALSE(session.renameAsset("assets/textures/hero.png", "hero_1.png").success);

	// Valid rename preserves .meta UUID and supports undo/redo
	const auto renRes = session.renameAsset("assets/textures/hero.png", "knight");
	REQUIRE(renRes.success);
	CHECK(renRes.newVirtualPath == "assets/textures/knight.png");
	CHECK_FALSE(std::filesystem::exists(projDir / "assets/textures/hero.png"));
	CHECK(std::filesystem::exists(projDir / "assets/textures/knight.png"));
	CHECK(std::filesystem::exists(projDir / "assets/textures/knight.png.meta"));

	const verya::AssetRecord *afterRec = session.assetDb().findByPath("assets/textures/knight.png");
	REQUIRE(afterRec != nullptr);
	CHECK(afterRec->uuid == originalUuid);

	CHECK(session.undo());
	CHECK(std::filesystem::exists(projDir / "assets/textures/hero.png"));
	CHECK(session.redo());
	CHECK(std::filesystem::exists(projDir / "assets/textures/knight.png"));

	// Create new scene file, rename logical scene name + rename .vscene file via renameAsset
	REQUIRE(session.createSceneFile("LevelTwo"));
	CHECK(session.currentScenePath() == "scenes/LevelTwo.vscene");
	CHECK(std::filesystem::exists(projDir / "scenes/LevelTwo.vscene"));

	REQUIRE(session.renameScene("BossArena"));
	CHECK(session.scene().name() == "BossArena");
	const auto sceneRenameRes = session.renameAsset(session.currentScenePath(), "BossArena");
	REQUIRE(sceneRenameRes.success);
	CHECK(session.currentScenePath() == "scenes/BossArena.vscene");
	CHECK(std::filesystem::exists(projDir / "scenes/BossArena.vscene"));
	CHECK_FALSE(std::filesystem::exists(projDir / "scenes/LevelTwo.vscene"));
	REQUIRE(session.saveScene());

	// Close project clears project state cleanly
	session.closeProject();
	CHECK_FALSE(session.hasProject());
	CHECK_FALSE(session.hasUnsavedChanges());
}

TEST_CASE("CliRunner and EditorLuaRunner expose new asset/scene management parity")
{
	ScopedTempDir temp("verya_m9_cli_lua_test");
	const std::filesystem::path projDir = temp.path / "AutomationProj";
	const std::filesystem::path extPng = temp.path / "coin.png";
	writeDummyFile(extPng, "COINDATA");

	verya::EditorSession initSess;
	REQUIRE(initSess.createProject(projDir.string(), "AutomationProj"));
	initSess.closeProject();

	// CLI parity: asset import -> asset rename -> scene rename
	CHECK(verya::CliRunner::runArgs({ "asset", "import", projDir.string(), extPng.string() }) == 0);
	CHECK(std::filesystem::exists(projDir / "assets/textures/coin.png"));

	CHECK(verya::CliRunner::runArgs({ "asset", "rename", projDir.string(), "assets/textures/coin.png", "gold_coin.png" }) == 0);
	CHECK(std::filesystem::exists(projDir / "assets/textures/gold_coin.png"));

	CHECK(verya::CliRunner::runArgs({ "scene", "rename", projDir.string(), "scenes/main.vscene", "--name", "TitleStage" }) == 0);
	{
		verya::EditorSession verifyCli;
		REQUIRE(verifyCli.openProject(projDir.string()));
		CHECK(verifyCli.scene().name() == "TitleStage");
	}

	// Lua parity: editor.assetImport / assetRename / sceneRename / isDirty / projectClose
	const std::filesystem::path extWav = temp.path / "sfx.wav";
	writeDummyFile(extWav, "SFXDATA");

	verya::EditorSession luaSess;
	REQUIRE(luaSess.openProject(projDir.string()));

	const std::string luaCode =
	    "local ok, p = editor.assetImport([[" + extWav.string() + "]])\n" "assert(ok and p == 'assets/audio/sfx.wav', tostring(p))\n" "local ok2, np = editor.assetRename(p, 'pickup.wav')\n" "assert(ok2 and np == 'assets/audio/pickup.wav', tostring(np))\n" "assert(editor.sceneRename('FinalStage'))\n" "assert(editor.sceneSave('scenes/FinalStage.vscene'))\n" "assert(type(editor.isDirty()) == 'boolean')\n" "editor.projectClose()\n";

	std::string luaErr;
	REQUIRE(verya::EditorLuaRunner::executeString(luaSess, luaCode, "m9_lua_test", luaErr));
	CHECK(luaErr.empty());
	CHECK(std::filesystem::exists(projDir / "assets/audio/pickup.wav"));
	CHECK(std::filesystem::exists(projDir / "scenes/FinalStage.vscene"));
	CHECK_FALSE(luaSess.hasProject());

	// Localization sanity: key Launcher/Settings strings resolve in both en and zh-CN
	auto &loc = verya::Localization::instance();
	CHECK(loc.setLanguageByCode("en"));
	CHECK(loc.get("launcher.title") != "launcher.title");
	CHECK(loc.get("settings.title") != "settings.title");
	CHECK(loc.setLanguageByCode("zh-CN"));
	CHECK(loc.get("launcher.title") != "launcher.title");
	CHECK(loc.get("settings.title") != "settings.title");
	CHECK(loc.setLanguageByCode("en"));
}
