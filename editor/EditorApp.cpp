#include "EditorApp.h"
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/editor/FileDialog.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/TilemapLoader.h>
#include <verya/platform/Paths.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_internal.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
	#define GLFW_EXPOSE_NATIVE_WIN32
	#include <GLFW/glfw3.h>
	#include <GLFW/glfw3native.h>
#endif

namespace verya {

namespace {

ImVec4 toImVec4(const Vec4 &v)
{
	return ImVec4(v.x, v.y, v.z, v.w);
}

void copyToBuffer(char *dst, size_t dstSize, const std::string &src)
{
	if (!dst || dstSize == 0)
		return;
	std::snprintf(dst, dstSize, "%s", src.c_str());
}

void pushAccentButtonStyle(const Vec4 &base)
{
	const ImVec4 hov(std::min(1.0f, base.x + 0.08f), std::min(1.0f, base.y + 0.08f), std::min(1.0f, base.z + 0.08f), 1.0f);
	const ImVec4 act(std::max(0.0f, base.x - 0.06f), std::max(0.0f, base.y - 0.06f), std::max(0.0f, base.z - 0.06f), 1.0f);
	ImGui::PushStyleColor(ImGuiCol_Button, toImVec4(base));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
}

void popAccentButtonStyle()
{
	ImGui::PopStyleColor(3);
}

ImGuiKey tokenToImGuiKey(const std::string &tok)
{
	if (tok.size() == 1)
	{
		const char c = tok[0];
		if (c >= 'A' && c <= 'Z')
			return static_cast<ImGuiKey>(ImGuiKey_A + (c - 'A'));
		if (c >= '0' && c <= '9')
			return static_cast<ImGuiKey>(ImGuiKey_0 + (c - '0'));
		if (c == ',')
			return ImGuiKey_Comma;
		if (c == '.')
			return ImGuiKey_Period;
		if (c == '/')
			return ImGuiKey_Slash;
		if (c == '-')
			return ImGuiKey_Minus;
	}
	if (tok == "F1")
		return ImGuiKey_F1;
	if (tok == "F2")
		return ImGuiKey_F2;
	if (tok == "F3")
		return ImGuiKey_F3;
	if (tok == "F4")
		return ImGuiKey_F4;
	if (tok == "F5")
		return ImGuiKey_F5;
	if (tok == "F6")
		return ImGuiKey_F6;
	if (tok == "F7")
		return ImGuiKey_F7;
	if (tok == "F8")
		return ImGuiKey_F8;
	if (tok == "F9")
		return ImGuiKey_F9;
	if (tok == "F10")
		return ImGuiKey_F10;
	if (tok == "F11")
		return ImGuiKey_F11;
	if (tok == "F12")
		return ImGuiKey_F12;
	if (tok == "Space")
		return ImGuiKey_Space;
	if (tok == "Enter")
		return ImGuiKey_Enter;
	if (tok == "Delete")
		return ImGuiKey_Delete;
	if (tok == "Plus")
		return ImGuiKey_Equal;
	return ImGuiKey_None;
}

std::string imGuiKeyToToken(ImGuiKey k)
{
	if (k >= ImGuiKey_A && k <= ImGuiKey_Z)
		return std::string(1, static_cast<char>('A' + (k - ImGuiKey_A)));
	if (k >= ImGuiKey_0 && k <= ImGuiKey_9)
		return std::string(1, static_cast<char>('0' + (k - ImGuiKey_0)));
	if (k >= ImGuiKey_F1 && k <= ImGuiKey_F12)
		return "F" + std::to_string(1 + (k - ImGuiKey_F1));
	if (k == ImGuiKey_Comma)
		return ",";
	if (k == ImGuiKey_Period)
		return ".";
	if (k == ImGuiKey_Slash)
		return "/";
	if (k == ImGuiKey_Space)
		return "Space";
	if (k == ImGuiKey_Enter || k == ImGuiKey_KeypadEnter)
		return "Enter";
	if (k == ImGuiKey_Delete)
		return "Delete";
	return {};
}

float computeNiceGridStep(float approxWorldStep)
{
	if (approxWorldStep <= 1.0f)
		return 1.0f;
	const float mag = std::pow(10.0f, std::floor(std::log10(approxWorldStep)));
	const float norm = approxWorldStep / mag;
	if (norm < 1.5f)
		return 1.0f * mag;
	if (norm < 3.5f)
		return 2.0f * mag;
	if (norm < 7.5f)
		return 5.0f * mag;
	return 10.0f * mag;
}

} // namespace

///////////////////////////////////////////////////////////
// CONSTRUCTORS and DESTRUCTOR
///////////////////////////////////////////////////////////

EditorApp::~EditorApp() = default;

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

int EditorApp::run(int argc, char **argv)
{
	int smokeFrames = -1;
	int themeStressCount = 0;
	std::string openProjDir;
	std::string screenshotPath;
	bool noVsync = false;
	bool startFullscreen = false;
	bool forceOpenSettings = false;
	bool forceOpenNewProject = false;
	bool hasLangArg = false;
	bool hasScaleArg = false;
	std::string langArg;
	std::string uiScaleArg;

	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--cli" || arg == "script" || arg == "project" || arg == "export" || arg == "scene" || arg == "entity" || arg == "component" || arg == "asset" || arg == "batch")
		{
			std::vector<std::string> cliArgs;
			for (int j = (arg == "--cli" ? i + 1 : i); j < argc; ++j)
				cliArgs.emplace_back(argv[j]);
			return CliRunner::runArgs(cliArgs);
		}
		else if (arg == "--smoke-frames" && i + 1 < argc)
		{
			smokeFrames = std::stoi(argv[++i]);
		}
		else if (arg == "--project" && i + 1 < argc)
		{
			openProjDir = argv[++i];
		}
		else if (arg == "--screenshot" && i + 1 < argc)
		{
			screenshotPath = argv[++i];
		}
		else if (arg == "--no-vsync")
		{
			noVsync = true;
		}
		else if (arg == "--fullscreen")
		{
			startFullscreen = true;
		}
		else if (arg == "--open-settings")
		{
			forceOpenSettings = true;
		}
		else if (arg == "--open-new-project")
		{
			forceOpenNewProject = true;
		}
		else if (arg == "--test-theme-stress" && i + 1 < argc)
		{
			themeStressCount = std::stoi(argv[++i]);
		}
		else if (arg == "--ui-scale" && i + 1 < argc)
		{
			uiScaleArg = argv[++i];
			hasScaleArg = true;
		}
		else if (arg == "--lang" && i + 1 < argc)
		{
			langArg = argv[++i];
			hasLangArg = true;
		}
	}

	if (smokeFrames >= 0)
		FileDialog::setHeadlessMode(true);

	settings_.load();
	if (hasLangArg)
	{
		if (!Localization::instance().setLanguageByCode(langArg))
			VERYA_LOG_WARN("Editor", "Unsupported --lang value (use en or zh-CN)");
	}
	else
	{
		Localization::instance().setLanguageByCode(settings_.data().language);
	}

	copyToBuffer(newProjDirBuf_, sizeof(newProjDirBuf_), settings_.data().defaultProjectDir);
	copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
	copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
	syncExportBufferFromSettings();

	if (!openProjDir.empty())
	{
		if (session_.openProject(openProjDir))
		{
			settings_.recordRecentProject(session_.projectName(), session_.projectDir());
			settings_.save();
			mode_ = EditorMode::WORKSPACE;
			copyToBuffer(exportNameBuf_, sizeof(exportNameBuf_), session_.projectName());
		}
		else
		{
			launcherError_ = Localization::instance().get("launcher.err_open_failed");
			mode_ = EditorMode::PROJECT_MANAGER;
		}
	}
	else
	{
		mode_ = EditorMode::PROJECT_MANAGER;
	}

	if (forceOpenSettings)
	{
		showSettingsModal_ = true;
		openSettingsPopup_ = true;
	}
	if (forceOpenNewProject)
	{
		showNewProjectModal_ = true;
		openNewProjectPopup_ = true;
		newProjError_.clear();
	}

	WindowDesc winDesc;
	winDesc.title = Localization::instance().get("editor.title");
	winDesc.width = 1440;
	winDesc.height = 900;
	winDesc.visible = (smokeFrames < 0);
	if (!window_.create(winDesc))
		return 1;
	updateWindowTitle();
	if (startFullscreen)
		window_.setFullscreen(true);

	float scaleX = 1.0f;
	float scaleY = 1.0f;
	window_.contentScale(scaleX, scaleY);
	dpiScale_ = std::clamp(std::max(scaleX, scaleY), 1.0f, 4.0f);
	if (hasScaleArg && !uiScaleArg.empty())
	{
		try
		{
			settings_.data().uiScale = std::clamp(std::stof(uiScaleArg), 0.75f, 2.5f);
			settings_.data().followSystemDpi = false;
		}
		catch (...)
		{
			VERYA_LOG_WARN("Editor", "Invalid --ui-scale value: ", uiScaleArg);
		}
	}

	VulkanContextDesc rhiDesc;
	rhiDesc.appName = "VeryaEditor";
	rhiDesc.window = &window_;
	rhiDesc.vsync = !noVsync;
	if (!rhi_.initialize(rhiDesc))
		return 1;

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	if (smokeFrames >= 0)
		io.IniFilename = nullptr;

	// Load CJK font so Simplified Chinese & English render crisply (ImGui 1.92 loads glyphs dynamically)
	const std::string cjkFont = SDFFont::findSystemCJKFontPath();
	if (!cjkFont.empty())
	{
		io.Fonts->AddFontFromFileTTF(cjkFont.c_str(), 17.0f);
		usingTtfFont_ = true;
	}
	else
	{
		io.Fonts->AddFontDefault();
	}

	ImGui_ImplGlfw_InitForVulkan(window_.nativeHandle(), true);
	initRegistries();
	buildBaseThemeStyle();
	applyUiScale();

	if (themeStressCount > 0)
	{
		const EditorTheme origTheme = settings_.data().theme;
		const ImGuiStyle baseline = ImGui::GetStyle();
		for (int i = 0; i < themeStressCount; ++i)
		{
			settings_.data().theme = static_cast<EditorTheme>(i % 3);
			buildBaseThemeStyle();
			applyUiScale();
		}
		settings_.data().theme = origTheme;
		buildBaseThemeStyle();
		applyUiScale();
		const ImGuiStyle &after = ImGui::GetStyle();
		const float padDiff = std::abs(after.FramePadding.x - baseline.FramePadding.x) + std::abs(after.WindowMinSize.x - baseline.WindowMinSize.x);
		VERYA_LOG_INFO("Editor", "Theme stress (", themeStressCount, " switches) style delta=", padDiff);
		if (padDiff > 0.01f)
		{
			VERYA_LOG_ERROR("Editor", "Theme switching is NOT idempotent! Delta=", padDiff);
			return 2;
		}
	}

	{
		pipeline_.initialize(rhi_.device(), rhi_.commandList());
		imguiBackend_.initialize(rhi_.device(), rhi_.commandList());
		assetManager_.initialize(rhi_.device(), &session_.vfs(), &session_.assetDb());
		defaultFont_ = std::make_unique<SDFFont>();
		defaultFont_->loadFromFile("", 28.0f, 1024);

		ensureViewportRenderTargets(desiredVpW_, desiredVpH_);

		int frame = 0;
		float hotReloadAccum = 0.0f;
		while (!window_.shouldClose())
		{
			window_.pollEvents();
			processDeferredFileDialog();
			const float dt = clock_.tick();
			frameTimeHistory_[frameHistoryIdx_] = dt * 1000.0f;
			frameHistoryIdx_ = (frameHistoryIdx_ + 1) % frameTimeHistory_.size();

			if (mode_ == EditorMode::WORKSPACE)
			{
				hotReloadAccum += dt;
				if (hotReloadAccum >= 0.25f)
				{
					hotReloadAccum = 0.0f;
					session_.hotReload().poll(session_.assetDb(), nullptr, [&](const std::string &vpath, AssetType type) {
						const std::string norm = VFS::normalizePath(vpath);
						if (type == AssetType::TEXTURE)
						{
							rhi_.waitIdle();
							assetManager_.invalidateTexture(norm);
						}
						else if (type == AssetType::SCRIPT)
						{
							session_.lua().reloadScript(norm);
						}
					});
				}
			}

			if (window_.consumeResizedFlag() && !window_.isMinimized())
				rhi_.resizeSwapchain(window_.framebufferWidth(), window_.framebufferHeight());
			pollContentScale();

			if (mode_ == EditorMode::WORKSPACE)
			{
				ensureViewportRenderTargets(desiredVpW_, desiredVpH_);
				if (session_.playState() == PlayState::PLAYING)
					session_.stepSimulation(dt);
				else
					session_.scene().updateWorldTransforms();

				const bool dirtyNow = session_.hasUnsavedChanges();
				if (dirtyNow != hasPersistedDirtyState_)
				{
					hasPersistedDirtyState_ = dirtyNow;
					updateWindowTitle();
				}
			}

			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();
			handleShortcuts();

			if (mode_ == EditorMode::PROJECT_MANAGER)
			{
				drawProjectManager();
			}
			else
			{
				if (resetDockRequested_)
				{
					ImGui::DockContextClearNodes(ImGui::GetCurrentContext(), 0, true);
					dockLayoutInitialized_ = false;
				}
				const ImGuiID dockId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
				if (!dockLayoutInitialized_ || resetDockRequested_)
				{
					dockLayoutInitialized_ = true;
					if (resetDockRequested_ || !ImGui::DockBuilderGetNode(dockId) || !ImGui::DockBuilderGetNode(dockId)->IsSplitNode())
						setupDefaultDockLayout(dockId);
					resetDockRequested_ = false;
				}

				drawMenuBar();
				drawViewportPanel();
				drawHierarchyPanel();
				drawInspectorPanel();
				drawAssetBrowserPanel();
				drawConsolePanel();
				drawProfilerPanel();
				drawAudioDebugPanel();
				drawRenderDebugPanel();
			}

			drawNewProjectModal();
			drawSettingsModal();
			drawUnsavedChangesModal();
			drawNewSceneModal();
			drawRenameSceneModal();
			drawRenameAssetModal();
			drawExportModal();
			drawMissingProjectModal();
			drawDeleteProjectModal();
			drawDeleteEntityModal();
			drawAddScriptModal();

			ImGui::Render();

			if (!window_.isMinimized() && rhi_.beginFrame())
			{
				auto *cmd = rhi_.commandList();
				cmd->open();

				if (mode_ == EditorMode::WORKSPACE)
				{
					editorCamera_.setViewportSize(pipeline_.finalRT().width(), pipeline_.finalRT().height());
					RenderFrameCallbacks frameCbs;
					frameCbs.resolveTexture = [this](const AssetRef &a, const AssetRef &n) {
						return resolveEditorTexture(a, n);
					};
					frameCbs.defaultFont = defaultFont_.get();
					frameCbs.clearColor = Color(0.08f, 0.10f, 0.14f, 1.0f);
					frameCbs.bypassLighting = bypassLighting_;
					frameCbs.bypassPostProcess = bypassPostProcess_;
					frameCbs.submitExtraWorld = [this](Renderer2D &r) {
						submitEditorTilemaps();
						session_.particles().submit(session_.scene(), r, [this](const AssetRef &a, const AssetRef &n) {
							return resolveEditorTexture(a, n);
						});
						DebugDraw2D::submitSceneDebug(session_.scene(), editorCamera_, session_.debugDrawFlags(), r);
					};
					pipeline_.renderFrame(rhi_.device(), cmd, session_.scene(), editorCamera_, dt, static_cast<float>(clock_.elapsedTime()), frameCbs);
				}

				const nvrhi::Color clearCol(swapchainClearColor_.x, swapchainClearColor_.y, swapchainClearColor_.z, 1.0f);
				const bool captureThisFrame = !screenshotPath.empty() && ((smokeFrames > 0 && frame == smokeFrames - 1) || (smokeFrames < 0 && frame == 2));
				if (captureThisFrame)
				{
					const uint32 sw = rhi_.swapchainWidth();
					const uint32 sh = rhi_.swapchainHeight();
					if (screenshotRT_.width() != sw || screenshotRT_.height() != sh)
						screenshotRT_.create(rhi_.device(), sw, sh, nvrhi::Format::RGBA8_UNORM, "EditorScreenshotRT");
					nvrhi::utils::ClearColorAttachment(cmd, screenshotRT_.framebuffer(), 0, clearCol);
					imguiBackend_.renderDrawData(ImGui::GetDrawData(), cmd, screenshotRT_.framebuffer());
					cmd->copyTexture(rhi_.currentBackbuffer(), nvrhi::TextureSlice(), screenshotRT_.colorTexture(), nvrhi::TextureSlice());
				}
				else
				{
					nvrhi::utils::ClearColorAttachment(cmd, rhi_.currentBackbufferFramebuffer(), 0, clearCol);
					imguiBackend_.renderDrawData(ImGui::GetDrawData(), cmd, rhi_.currentBackbufferFramebuffer());
				}

				cmd->close();
				rhi_.device()->executeCommandList(cmd);
				rhi_.endFrame();

				if (captureThisFrame)
					Renderer2D::saveRenderTargetPNG(rhi_.device(), cmd, screenshotRT_, screenshotPath);

				if (mode_ == EditorMode::WORKSPACE && videoRecorder_.isRecording() && pipeline_.finalRT().isValid())
				{
					std::vector<uint8> pixels;
					if (pipeline_.finalRT().readbackRGBA8(rhi_.device(), cmd, pixels))
						videoRecorder_.pushFrameRGBA8(pixels.data(), pipeline_.finalRT().width(), pipeline_.finalRT().height());
				}
			}

			// Intercept OS close if unsaved changes exist (unless headless smoke mode or confirmed discard)
			if (smokeFrames < 0 && !allowExitWithoutPrompt_ && window_.shouldClose() && mode_ == EditorMode::WORKSPACE && session_.hasUnsavedChanges())
			{
				window_.setShouldClose(false);
				requestGuardedAction(PendingAction::EXIT_APP);
			}

			++frame;
			if (smokeFrames >= 0 && frame >= smokeFrames)
				break;
		}

		rhi_.waitIdle();
		if (videoRecorder_.isRecording())
			videoRecorder_.stop();
		tilemapCache_.clear();
		assetManager_.shutdown();
		defaultFont_.reset();
		screenshotRT_ = RenderTarget2D();
		imguiBackend_.shutdown();
		pipeline_.shutdown();
	}

	settings_.save();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	rhi_.shutdown();
	window_.destroy();
	return 0;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void EditorApp::initRegistries()
{
	moduleRegistry_.registerModule({ "hierarchy", "panel.hierarchy", "left_top", true, true });
	moduleRegistry_.registerModule({ "assets", "panel.assets", "left_bot", true, true });
	moduleRegistry_.registerModule({ "viewport", "panel.viewport", "center_top", true, true });
	moduleRegistry_.registerModule({ "console", "panel.console", "center_bot", true, true });
	moduleRegistry_.registerModule({ "inspector", "panel.inspector", "right_top", true, true });
	moduleRegistry_.registerModule({ "profiler", "panel.profiler", "right_bot", true, true });
	moduleRegistry_.registerModule({ "audio_debug", "panel.audio_debug", "right_bot", false, true });
	moduleRegistry_.registerModule({ "render_debug", "panel.render_debug", "right_bot", false, true });
	moduleRegistry_.importVisibilityMap(settings_.data().moduleVisibility);

	shortcutRegistry_.registerAction("play_toggle", "shortcut.play_toggle", "F5");
	shortcutRegistry_.registerAction("stop", "shortcut.stop", "Shift+F5");
	shortcutRegistry_.registerAction("step", "shortcut.step", "F10");
	shortcutRegistry_.registerAction("save_scene", "shortcut.save_scene", "Ctrl+S");
	shortcutRegistry_.registerAction("undo", "shortcut.undo", "Ctrl+Z");
	shortcutRegistry_.registerAction("redo", "shortcut.redo", "Ctrl+Y");
	shortcutRegistry_.registerAction("open_settings", "shortcut.open_settings", "Ctrl+,");
	shortcutRegistry_.registerAction("tool_move", "shortcut.tool_move", "W");
	shortcutRegistry_.registerAction("tool_rotate", "shortcut.tool_rotate", "E");
	shortcutRegistry_.registerAction("tool_scale", "shortcut.tool_scale", "R");
	shortcutRegistry_.registerAction("tool_shear", "shortcut.tool_shear", "T");
	shortcutRegistry_.registerAction("reset_camera", "shortcut.reset_camera", "F");
	shortcutRegistry_.registerAction("duplicate_entity", "shortcut.duplicate_entity", "Ctrl+C");
	shortcutRegistry_.registerAction("paste_entity", "shortcut.paste_entity", "Ctrl+V");
	shortcutRegistry_.importMap(settings_.data().customShortcuts);

	auto registerEntityActions = [&](const std::string &scope) {
		contextMenuRegistry_.clearScope(scope);
		contextMenuRegistry_.registerItem(scope, { "rename", "ctx.rename", 10, false, []() { return true; }, [this]() { return session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity()); }, [this]() {
			    const Entity sel = session_.selectedEntity();
			    if (!sel.isValid())
				    return;
			    const auto *tag = session_.scene().registry().tryGet<TagComponent>(sel);
			    copyToBuffer(renameEntityBuf_, sizeof(renameEntityBuf_), tag ? tag->name : "");
			    renameEntityTarget_ = sel;
			    openRenameEntityPopup_ = true; } });
		contextMenuRegistry_.registerItem(scope, { "add_script", "ctx.add_script", 25, false, []() { return true; }, [this]() { return session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity()); }, [this]() { openAddScriptModal(session_.selectedEntity()); } });
		contextMenuRegistry_.registerItem(scope, { "cut", "ctx.cut", 40, true, []() { return true; }, [this]() { return session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity()); }, [this]() {
			    const Entity sel = session_.selectedEntity();
			    entityClipboardJson_ = session_.serializeEntityClipboard(sel);
			    if (!entityClipboardJson_.empty())
				    session_.deleteEntity(sel); } });
		contextMenuRegistry_.registerItem(scope, { "copy", "ctx.copy", 50, false, []() { return true; }, [this]() { return session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity()); }, [this]() { entityClipboardJson_ = session_.serializeEntityClipboard(session_.selectedEntity()); } });
		contextMenuRegistry_.registerItem(scope, { "paste", "ctx.paste", 60, false, []() { return true; }, [this]() { return !entityClipboardJson_.empty(); }, [this]() {
			    const Entity e = session_.pasteEntityClipboard(entityClipboardJson_);
			    if (e.isValid())
				    session_.setSelectedEntity(e); } });
		contextMenuRegistry_.registerItem(scope, { "delete", "ctx.delete", 90, true, []() { return true; }, [this]() { return session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity()); }, [this]() { openDeleteEntityModal(session_.selectedEntity()); } });
	};
	registerEntityActions("hierarchy.entity");
	registerEntityActions("viewport.entity");
}

void EditorApp::saveModuleVisibilitySettings()
{
	settings_.data().moduleVisibility = moduleRegistry_.exportVisibilityMap();
	settings_.save();
}

void EditorApp::saveShortcutSettings()
{
	settings_.data().customShortcuts = shortcutRegistry_.exportMap();
	settings_.save();
}

void EditorApp::buildBaseThemeStyle()
{
	// Construct a fresh 1.0x unscaled ImGuiStyle every time so theme switches are 100% idempotent (Bug B fix)
	ImGuiStyle style;
	const EditorTheme theme = settings_.data().theme;
	if (theme == EditorTheme::LIGHT_STUDIO)
		ImGui::StyleColorsLight(&style);
	else
		ImGui::StyleColorsDark(&style);

	style.WindowPadding = ImVec2(10.0f, 10.0f);
	style.FramePadding = ImVec2(10.0f, 5.0f);
	style.CellPadding = ImVec2(8.0f, 4.0f);
	style.ItemSpacing = ImVec2(8.0f, 6.0f);
	style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
	style.ScrollbarSize = 13.0f;
	style.GrabMinSize = 10.0f;
	style.WindowRounding = 6.0f;
	style.ChildRounding = 6.0f;
	style.FrameRounding = 5.0f;
	style.PopupRounding = 6.0f;
	style.ScrollbarRounding = 6.0f;
	style.GrabRounding = 4.0f;
	style.TabRounding = 5.0f;
	style.WindowBorderSize = 1.0f;
	style.ChildBorderSize = 1.0f;
	style.PopupBorderSize = 1.0f;
	style.FrameBorderSize = 1.0f;

	ImVec4 *c = style.Colors;
	if (theme == EditorTheme::LIGHT_STUDIO)
	{
		swapchainClearColor_ = Vec4(0.93f, 0.94f, 0.96f, 1.00f);
		accentColor_ = Vec4(0.16f, 0.48f, 0.86f, 1.00f);
		dangerColor_ = Vec4(0.80f, 0.22f, 0.24f, 1.00f);
		successColor_ = Vec4(0.16f, 0.58f, 0.34f, 1.00f);

		c[ImGuiCol_Text] = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
		c[ImGuiCol_TextDisabled] = ImVec4(0.45f, 0.49f, 0.56f, 1.00f);
		c[ImGuiCol_WindowBg] = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
		c[ImGuiCol_ChildBg] = ImVec4(0.98f, 0.98f, 0.99f, 1.00f);
		c[ImGuiCol_PopupBg] = ImVec4(1.00f, 1.00f, 1.00f, 0.98f);
		c[ImGuiCol_Border] = ImVec4(0.80f, 0.83f, 0.88f, 1.00f);
		c[ImGuiCol_FrameBg] = ImVec4(0.91f, 0.93f, 0.96f, 1.00f);
		c[ImGuiCol_FrameBgHovered] = ImVec4(0.85f, 0.89f, 0.95f, 1.00f);
		c[ImGuiCol_FrameBgActive] = ImVec4(0.79f, 0.85f, 0.94f, 1.00f);
		c[ImGuiCol_TitleBg] = ImVec4(0.88f, 0.90f, 0.93f, 1.00f);
		c[ImGuiCol_TitleBgActive] = ImVec4(0.83f, 0.86f, 0.91f, 1.00f);
		c[ImGuiCol_MenuBarBg] = ImVec4(0.90f, 0.92f, 0.95f, 1.00f);
		c[ImGuiCol_Header] = ImVec4(0.20f, 0.52f, 0.88f, 0.22f);
		c[ImGuiCol_HeaderHovered] = ImVec4(0.20f, 0.52f, 0.88f, 0.34f);
		c[ImGuiCol_HeaderActive] = ImVec4(0.20f, 0.52f, 0.88f, 0.48f);
		c[ImGuiCol_Button] = ImVec4(0.86f, 0.89f, 0.93f, 1.00f);
		c[ImGuiCol_ButtonHovered] = ImVec4(0.78f, 0.83f, 0.90f, 1.00f);
		c[ImGuiCol_ButtonActive] = ImVec4(0.68f, 0.77f, 0.88f, 1.00f);
		c[ImGuiCol_Tab] = ImVec4(0.88f, 0.90f, 0.93f, 1.00f);
		c[ImGuiCol_TabHovered] = ImVec4(0.76f, 0.83f, 0.92f, 1.00f);
		c[ImGuiCol_TabSelected] = ImVec4(0.97f, 0.98f, 1.00f, 1.00f);
		c[ImGuiCol_CheckMark] = toImVec4(accentColor_);
		c[ImGuiCol_SliderGrab] = toImVec4(accentColor_);
		c[ImGuiCol_DockingPreview] = ImVec4(0.18f, 0.50f, 0.88f, 0.45f);
	}
	else if (theme == EditorTheme::MIDNIGHT_BLUE)
	{
		swapchainClearColor_ = Vec4(0.06f, 0.08f, 0.13f, 1.00f);
		accentColor_ = Vec4(0.26f, 0.54f, 0.95f, 1.00f);
		dangerColor_ = Vec4(0.78f, 0.25f, 0.28f, 1.00f);
		successColor_ = Vec4(0.18f, 0.60f, 0.40f, 1.00f);

		c[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.10f, 0.16f, 1.00f);
		c[ImGuiCol_ChildBg] = ImVec4(0.07f, 0.09f, 0.14f, 1.00f);
		c[ImGuiCol_PopupBg] = ImVec4(0.10f, 0.13f, 0.20f, 0.98f);
		c[ImGuiCol_Border] = ImVec4(0.19f, 0.25f, 0.38f, 0.90f);
		c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.16f, 0.25f, 1.00f);
		c[ImGuiCol_FrameBgHovered] = ImVec4(0.17f, 0.23f, 0.35f, 1.00f);
		c[ImGuiCol_FrameBgActive] = ImVec4(0.21f, 0.29f, 0.44f, 1.00f);
		c[ImGuiCol_TitleBg] = ImVec4(0.06f, 0.08f, 0.12f, 1.00f);
		c[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.14f, 0.22f, 1.00f);
		c[ImGuiCol_MenuBarBg] = ImVec4(0.07f, 0.09f, 0.15f, 1.00f);
		c[ImGuiCol_Header] = ImVec4(0.20f, 0.38f, 0.68f, 0.65f);
		c[ImGuiCol_HeaderHovered] = ImVec4(0.25f, 0.47f, 0.80f, 0.85f);
		c[ImGuiCol_HeaderActive] = ImVec4(0.28f, 0.54f, 0.90f, 1.00f);
		c[ImGuiCol_Button] = ImVec4(0.16f, 0.22f, 0.34f, 1.00f);
		c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.32f, 0.48f, 1.00f);
		c[ImGuiCol_ButtonActive] = ImVec4(0.24f, 0.48f, 0.80f, 1.00f);
		c[ImGuiCol_Tab] = ImVec4(0.10f, 0.13f, 0.20f, 1.00f);
		c[ImGuiCol_TabHovered] = ImVec4(0.20f, 0.36f, 0.60f, 0.90f);
		c[ImGuiCol_TabSelected] = ImVec4(0.16f, 0.30f, 0.50f, 1.00f);
		c[ImGuiCol_CheckMark] = toImVec4(accentColor_);
		c[ImGuiCol_SliderGrab] = toImVec4(accentColor_);
		c[ImGuiCol_DockingPreview] = ImVec4(0.26f, 0.54f, 0.92f, 0.70f);
	}
	else // DARK_SLATE
	{
		swapchainClearColor_ = Vec4(0.09f, 0.10f, 0.12f, 1.00f);
		accentColor_ = Vec4(0.23f, 0.52f, 0.88f, 1.00f);
		dangerColor_ = Vec4(0.76f, 0.24f, 0.24f, 1.00f);
		successColor_ = Vec4(0.18f, 0.56f, 0.34f, 1.00f);

		c[ImGuiCol_WindowBg] = ImVec4(0.11f, 0.12f, 0.15f, 1.00f);
		c[ImGuiCol_ChildBg] = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
		c[ImGuiCol_PopupBg] = ImVec4(0.13f, 0.14f, 0.18f, 0.98f);
		c[ImGuiCol_Border] = ImVec4(0.22f, 0.25f, 0.31f, 0.88f);
		c[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.18f, 0.22f, 1.00f);
		c[ImGuiCol_FrameBgHovered] = ImVec4(0.21f, 0.24f, 0.30f, 1.00f);
		c[ImGuiCol_FrameBgActive] = ImVec4(0.24f, 0.29f, 0.37f, 1.00f);
		c[ImGuiCol_TitleBg] = ImVec4(0.08f, 0.09f, 0.12f, 1.00f);
		c[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
		c[ImGuiCol_MenuBarBg] = ImVec4(0.09f, 0.10f, 0.13f, 1.00f);
		c[ImGuiCol_Header] = ImVec4(0.20f, 0.34f, 0.54f, 0.70f);
		c[ImGuiCol_HeaderHovered] = ImVec4(0.24f, 0.42f, 0.68f, 0.85f);
		c[ImGuiCol_HeaderActive] = ImVec4(0.26f, 0.48f, 0.76f, 1.00f);
		c[ImGuiCol_Button] = ImVec4(0.20f, 0.24f, 0.30f, 1.00f);
		c[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.34f, 0.46f, 1.00f);
		c[ImGuiCol_ButtonActive] = ImVec4(0.21f, 0.45f, 0.75f, 1.00f);
		c[ImGuiCol_Tab] = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
		c[ImGuiCol_TabHovered] = ImVec4(0.22f, 0.36f, 0.56f, 0.90f);
		c[ImGuiCol_TabSelected] = ImVec4(0.18f, 0.31f, 0.48f, 1.00f);
		c[ImGuiCol_CheckMark] = toImVec4(accentColor_);
		c[ImGuiCol_SliderGrab] = toImVec4(accentColor_);
		c[ImGuiCol_DockingPreview] = ImVec4(0.26f, 0.54f, 0.88f, 0.70f);
	}

	style.FontSizeBase = usingTtfFont_ ? 17.0f : 13.0f;
	baseStyle_ = style;
}

void EditorApp::applyUiScale()
{
	const float baseDpi = settings_.data().followSystemDpi ? dpiScale_ : 1.0f;
	const float effective = std::clamp(baseDpi * settings_.data().uiScale, 0.75f, 3.5f);
	ImGuiStyle &style = ImGui::GetStyle();
	style = baseStyle_;
	style.ScaleAllSizes(effective);
	style.FontScaleMain = effective;
	style.FontScaleDpi = 1.0f;
	style.FontSizeBase = usingTtfFont_ ? 17.0f : 0.0f;
	appliedUiScale_ = effective;
}

void EditorApp::pollContentScale()
{
	float sx = 1.0f;
	float sy = 1.0f;
	window_.contentScale(sx, sy);
	const float newDpi = std::clamp(std::max(sx, sy), 1.0f, 4.0f);
	if (std::abs(newDpi - dpiScale_) > 0.01f)
	{
		dpiScale_ = newDpi;
		if (settings_.data().followSystemDpi)
			applyUiScale();
	}
}

bool EditorApp::isChordTriggered(const KeyChord &chord) const
{
	if (chord.empty())
		return false;

	const ImGuiIO &io = ImGui::GetIO();
	bool needCtrl = false;
	bool needShift = false;
	bool needAlt = false;
	std::vector<ImGuiKey> mainKeys;
	for (const std::string &tok : chord.keys)
	{
		if (tok == "Ctrl")
			needCtrl = true;
		else if (tok == "Shift")
			needShift = true;
		else if (tok == "Alt")
			needAlt = true;
		else
		{
			const ImGuiKey mk = tokenToImGuiKey(tok);
			if (mk == ImGuiKey_None)
				return false;
			mainKeys.push_back(mk);
		}
	}
	if (io.KeyCtrl != needCtrl || io.KeyShift != needShift || io.KeyAlt != needAlt || mainKeys.empty())
		return false;

	bool anyPressed = false;
	for (ImGuiKey k : mainKeys)
	{
		if (!ImGui::IsKeyDown(k) && !ImGui::IsKeyPressed(k, false))
			return false;
		if (ImGui::IsKeyPressed(k, false))
			anyPressed = true;
	}
	return anyPressed;
}

void EditorApp::handleShortcuts()
{
	ImGuiIO &io = ImGui::GetIO();
	if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
		window_.toggleFullscreen();

	if (io.WantTextInput || !capturingShortcutId_.empty())
		return;

	auto triggered = [&](const char *id) {
		const ShortcutAction *act = shortcutRegistry_.findAction(id);
		return act && isChordTriggered(act->currentChord);
	};

	if (triggered("open_settings"))
	{
		copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
		copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
		shortcutErrorMsg_.clear();
		showSettingsModal_ = true;
		openSettingsPopup_ = true;
		return;
	}

	if (mode_ == EditorMode::WORKSPACE)
	{
		if (triggered("play_toggle"))
		{
			if (session_.playState() == PlayState::PLAYING)
				session_.pause();
			else
				session_.play();
		}
		else if (triggered("stop"))
		{
			session_.stop();
		}
		else if (triggered("step"))
		{
			session_.stepSimulation(1.0f / 60.0f);
		}
		else if (triggered("save_scene") && session_.hasProject())
		{
			if (session_.saveScene())
				updateWindowTitle();
		}
		else if (triggered("undo"))
		{
			session_.undo();
		}
		else if (triggered("redo"))
		{
			session_.redo();
		}
		else if (triggered("tool_move"))
		{
			toolMode_ = ViewportToolMode::MOVE;
		}
		else if (triggered("tool_rotate"))
		{
			toolMode_ = ViewportToolMode::ROTATE;
		}
		else if (triggered("tool_scale"))
		{
			toolMode_ = ViewportToolMode::SCALE;
		}
		else if (triggered("tool_shear"))
		{
			toolMode_ = ViewportToolMode::SHEAR;
		}
		else if (triggered("reset_camera"))
		{
			editorCamera_.setPosition(Vec2(0.0f));
			editorCamera_.setZoom(1.0f);
		}
		else if (triggered("duplicate_entity") && session_.selectedEntity().isValid())
		{
			entityClipboardJson_ = session_.serializeEntityClipboard(session_.selectedEntity());
		}
		else if (triggered("paste_entity") && !entityClipboardJson_.empty())
		{
			const Entity e = session_.pasteEntityClipboard(entityClipboardJson_);
			if (e.isValid())
				session_.setSelectedEntity(e);
		}
	}

	if (!io.KeyCtrl)
		return;

	if (ImGui::IsKeyPressed(ImGuiKey_Equal, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, false))
	{
		settings_.data().uiScale = std::clamp(settings_.data().uiScale * 1.1f, 0.75f, 2.5f);
		applyUiScale();
		settings_.save();
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_Minus, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false))
	{
		settings_.data().uiScale = std::clamp(settings_.data().uiScale / 1.1f, 0.75f, 2.5f);
		applyUiScale();
		settings_.save();
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false))
	{
		settings_.data().uiScale = 1.0f;
		settings_.data().followSystemDpi = true;
		applyUiScale();
		settings_.save();
	}
}

void EditorApp::updateWindowTitle()
{
	auto &loc = Localization::instance();
	if (mode_ == EditorMode::PROJECT_MANAGER)
	{
		window_.setTitle(loc.get("launcher.title"));
		return;
	}
	std::string title;
	if (session_.hasProject())
		title = session_.projectName() + " - " + session_.scene().name();
	else
		title = session_.scene().name();
	if (session_.hasUnsavedChanges())
		title += "*";
	title += " - " + loc.get("editor.title");
	window_.setTitle(title);
}

void *EditorApp::nativeWindowHandle() const
{
#ifdef _WIN32
	if (window_.nativeHandle())
		return glfwGetWin32Window(window_.nativeHandle());
#endif
	return nullptr;
}

void EditorApp::setupDefaultDockLayout(uint32 dockspaceId)
{
	auto &loc = Localization::instance();
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const ImGuiID id = static_cast<ImGuiID>(dockspaceId);
	ImGui::DockBuilderRemoveNode(id);
	ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodePos(id, vp->WorkPos);
	ImGui::DockBuilderSetNodeSize(id, vp->WorkSize);

	ImGuiID dockMain = id;
	ImGuiID dockLeft = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.21f, nullptr, &dockMain);
	ImGuiID dockRight = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.28f, nullptr, &dockMain);
	ImGuiID dockLeftTop = 0;
	ImGuiID dockLeftBot = 0;
	ImGui::DockBuilderSplitNode(dockLeft, ImGuiDir_Down, 0.42f, &dockLeftBot, &dockLeftTop);

	ImGuiID dockRightTop = 0;
	ImGuiID dockRightBot = 0;
	ImGui::DockBuilderSplitNode(dockRight, ImGuiDir_Down, 0.36f, &dockRightBot, &dockRightTop);

	ImGuiID dockCenterTop = 0;
	ImGuiID dockCenterBot = 0;
	ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.26f, &dockCenterBot, &dockCenterTop);

	ImGui::DockBuilderDockWindow((loc.get("panel.hierarchy") + "###Hierarchy").c_str(), dockLeftTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.assets") + "###Assets").c_str(), dockLeftBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.viewport") + "###Viewport").c_str(), dockCenterTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.console") + "###Console").c_str(), dockCenterBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.inspector") + "###Inspector").c_str(), dockRightTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.profiler") + "###Profiler").c_str(), dockRightBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.audio_debug") + "###AudioDebug").c_str(), dockRightBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.render_debug") + "###RenderDebug").c_str(), dockRightBot);
	ImGui::DockBuilderFinish(id);
}

void EditorApp::ensureViewportRenderTargets(uint32 w, uint32 h)
{
	const uint32 cw = std::clamp(w, 64u, 8192u);
	const uint32 ch = std::clamp(h, 64u, 8192u);
	if (pipeline_.finalRT().isValid() && pipeline_.finalRT().width() == cw && pipeline_.finalRT().height() == ch)
		return;

	rhi_.waitIdle();
	imguiBackend_.clearTextureBindingCache();
	pipeline_.ensureSize(cw, ch, nvrhi::Format::RGBA8_UNORM);
}

ResolvedSpriteTextures EditorApp::resolveEditorTexture(const AssetRef &albedoRef, const AssetRef &normalRef)
{
	return assetManager_.resolveSpriteTextures(albedoRef, normalRef);
}

void EditorApp::submitEditorTilemaps()
{
	const auto &reg = session_.scene().registry();
	const Rectf camBounds = editorCamera_.worldBounds();
	reg.each<TilemapComponent>([&](Entity ent, const TilemapComponent &tm) {
		if (!tm.visible)
			return;
		if (const auto *tag = reg.tryGet<TagComponent>(ent))
		{
			if (!tag->active)
				return;
		}
		const auto *wt = reg.tryGet<WorldTransform2DComponent>(ent);
		if (wt && !wt->activeInHierarchy)
			return;
		const std::string vpath = session_.assetDb().resolvePath(tm.tilemap);
		if (vpath.empty())
			return;

		CachedTilemap &entry = tilemapCache_[ent.raw()];
		if (entry.resolvedPath != vpath)
		{
			entry.resolvedPath = vpath;
			entry.data = TilemapData{};
			entry.streamer.clear();
			entry.streamer.setChunkSize(tm.chunkSize);
			std::string text;
			if (session_.vfs().readString(vpath, text))
			{
				const std::string baseDir = std::filesystem::path(vpath).parent_path().generic_string();
				const bool isTmx = (vpath.size() >= 4 && vpath.compare(vpath.size() - 4, 4, ".tmx") == 0);
				const bool loaded = isTmx
				    ? TilemapLoader::loadFromTmxString(text, entry.data, baseDir)
				    : TilemapLoader::loadFromJsonString(text, entry.data, baseDir);
				if (loaded)
					entry.streamer.setMap(&entry.data);
			}
		}

		if (entry.data.width <= 0 || entry.data.height <= 0)
			return;

		const auto *tr = reg.tryGet<Transform2DComponent>(ent);
		const Vec2 mapOffset = wt ? wt->position : (reg.has<HierarchyComponent>(ent) ? session_.scene().computeWorldTransform(ent).position : (tr ? tr->position : Vec2(0.0f)));
		const Rectf localBounds(camBounds.x - mapOffset.x, camBounds.y - mapOffset.y, camBounds.w, camBounds.h);
		entry.streamer.update(localBounds, tm.activeRadiusChunks, tm.sortLayer, [&](const TilesetInfo &ts) -> ResolvedSpriteTextures {
			ResolvedSpriteTextures res;
			if (Texture2D *t = assetManager_.getTextureByPath(VFS::normalizePath(ts.imagePath)))
			{
				res.albedo = t->handle();
				res.sampler = t->sampler();
				res.pixelSize = Vec2(static_cast<float>(t->width()), static_cast<float>(t->height()));
			}
			return res;
		});
		entry.streamer.submit(pipeline_.renderer(), mapOffset);
	});
}

void EditorApp::enterWorkspaceWithProject(const std::string &dir)
{
	if (!session_.openProject(dir))
	{
		launcherError_ = Localization::instance().get("launcher.err_open_failed");
		return;
	}
	rhi_.waitIdle();
	tilemapCache_.clear();
	assetManager_.clear();
	selectedAssetPath_.clear();
	assetFeedbackMsg_.clear();
	launcherError_.clear();

	settings_.recordRecentProject(session_.projectName(), session_.projectDir());
	settings_.save();
	copyToBuffer(exportNameBuf_, sizeof(exportNameBuf_), session_.projectName());
	syncExportBufferFromSettings();

	mode_ = EditorMode::WORKSPACE;
	hasPersistedDirtyState_ = false;
	updateWindowTitle();
}

void EditorApp::requestGuardedAction(PendingAction action, const std::string &targetPath)
{
	if (mode_ == EditorMode::WORKSPACE && session_.hasUnsavedChanges())
	{
		pendingAction_ = action;
		pendingActionPath_ = targetPath;
		showUnsavedModal_ = true;
		openUnsavedPopup_ = true;
		return;
	}
	executePendingAction(action, targetPath);
}

void EditorApp::executePendingAction(PendingAction action, const std::string &targetPath)
{
	switch (action)
	{
		case PendingAction::NEW_PROJECT:
			copyToBuffer(newProjDirBuf_, sizeof(newProjDirBuf_), settings_.data().defaultProjectDir);
			newProjError_.clear();
			showNewProjectModal_ = true;
			openNewProjectPopup_ = true;
			break;
		case PendingAction::OPEN_PROJECT_DIALOG:
			promptOpenProjectDialog();
			break;
		case PendingAction::OPEN_PROJECT_PATH:
			enterWorkspaceWithProject(targetPath);
			break;
		case PendingAction::RETURN_TO_LAUNCHER:
			rhi_.waitIdle();
			if (videoRecorder_.isRecording())
				videoRecorder_.stop();
			tilemapCache_.clear();
			assetManager_.clear();
			session_.closeProject();
			mode_ = EditorMode::PROJECT_MANAGER;
			hasPersistedDirtyState_ = false;
			updateWindowTitle();
			break;
		case PendingAction::NEW_SCENE:
			copyToBuffer(newSceneNameBuf_, sizeof(newSceneNameBuf_), "Level1");
			copyToBuffer(newScenePathBuf_, sizeof(newScenePathBuf_), "");
			newSceneError_.clear();
			showNewSceneModal_ = true;
			openNewScenePopup_ = true;
			break;
		case PendingAction::OPEN_SCENE_DIALOG:
			promptOpenSceneDialog();
			break;
		case PendingAction::OPEN_SCENE_PATH:
			if (session_.loadScene(targetPath))
			{
				hasPersistedDirtyState_ = false;
				updateWindowTitle();
			}
			break;
		case PendingAction::EXIT_APP:
			allowExitWithoutPrompt_ = true;
			window_.requestClose();
			break;
		case PendingAction::NONE:
			break;
	}
}

void EditorApp::promptOpenProjectDialog()
{
	pendingDialog_ = DeferredDialogRequest::OPEN_PROJECT;
}

void EditorApp::promptOpenSceneDialog()
{
	pendingDialog_ = DeferredDialogRequest::OPEN_SCENE;
}

void EditorApp::promptImportAssetDialog()
{
	auto &loc = Localization::instance();
	if (!session_.hasProject())
	{
		assetFeedbackMsg_ = loc.get("asset.no_project");
		assetFeedbackIsError_ = true;
		return;
	}
	pendingDialog_ = DeferredDialogRequest::IMPORT_ASSET;
}

void EditorApp::processDeferredFileDialog()
{
	if (pendingDialog_ == DeferredDialogRequest::NONE)
		return;

	const DeferredDialogRequest req = pendingDialog_;
	pendingDialog_ = DeferredDialogRequest::NONE;

	auto &loc = Localization::instance();
	const bool zh = (loc.language() == Language::ZH_CN);
	rhi_.waitIdle();

	switch (req)
	{
		case DeferredDialogRequest::OPEN_PROJECT:
		{
			const FileDialogResult res = FileDialog::selectFolder(loc.get("action.open_project"), settings_.data().defaultProjectDir, nativeWindowHandle());
			if (res.accepted && !res.path.empty())
			{
				if (!EditorSettings::isProjectValid(res.path))
				{
					launcherError_ = loc.get("launcher.err_open_failed");
					VERYA_LOG_WARN("Editor", "Selected directory does not contain project.vproj: ", res.path);
				}
				else
				{
					enterWorkspaceWithProject(res.path);
				}
			}
			break;
		}
		case DeferredDialogRequest::OPEN_SCENE:
		{
			const std::string initDir = session_.hasProject() ? session_.resolveProjectPath("scenes") : settings_.data().defaultProjectDir;
			const FileDialogResult res = FileDialog::openFile(loc.get("action.open_scene"), FileDialog::sceneFilters(zh), initDir, nativeWindowHandle());
			if (res.accepted && !res.path.empty())
			{
				std::string target = res.path;
				if (session_.hasProject())
				{
					std::error_code ec;
					const std::filesystem::path rel = std::filesystem::relative(Paths::fromUtf8(res.path), Paths::fromUtf8(session_.projectDir()), ec);
					if (!ec && !rel.empty())
					{
						const std::string relStr = VFS::normalizePath(Paths::toUtf8(rel));
						if (relStr.rfind("..", 0) != 0)
							target = relStr;
					}
				}
				if (session_.loadScene(target))
				{
					hasPersistedDirtyState_ = false;
					updateWindowTitle();
				}
			}
			break;
		}
		case DeferredDialogRequest::SAVE_SCENE_AS:
		{
			if (session_.hasProject())
			{
				const FileDialogResult res = FileDialog::saveFile(loc.get("action.save_scene_as"), FileDialog::sceneFilters(zh), "scene.vscene", session_.resolveProjectPath("scenes"), nativeWindowHandle());
				if (res.accepted && !res.path.empty())
				{
					if (session_.saveScene(res.path))
						updateWindowTitle();
				}
			}
			break;
		}
		case DeferredDialogRequest::IMPORT_ASSET:
		{
			if (session_.hasProject())
			{
				const FileDialogResult res = FileDialog::openFile(loc.get("asset.import"), FileDialog::assetImportFilters(zh), session_.projectDir(), nativeWindowHandle());
				if (res.accepted && !res.path.empty())
				{
					const AssetImportResult imp = session_.importAsset(res.path);
					if (imp.success)
					{
						assetFeedbackMsg_ = loc.get("asset.import_success") + imp.virtualPath;
						assetFeedbackIsError_ = false;
						selectedAssetPath_ = imp.virtualPath;
					}
					else
					{
						assetFeedbackMsg_ = imp.errorMessage;
						assetFeedbackIsError_ = true;
					}
				}
			}
			break;
		}
		case DeferredDialogRequest::BROWSE_NEW_PROJECT_DIR:
		{
			const FileDialogResult f = FileDialog::selectFolder(loc.get("launcher.project_location"), newProjDirBuf_, nativeWindowHandle());
			if (f.accepted && !f.path.empty())
				copyToBuffer(newProjDirBuf_, sizeof(newProjDirBuf_), f.path);
			break;
		}
		case DeferredDialogRequest::BROWSE_EXPORT_DIR:
		{
			const FileDialogResult f = FileDialog::selectFolder(loc.get("export.output_dir"), exportDirBuf_, nativeWindowHandle());
			if (f.accepted && !f.path.empty())
				copyToBuffer(exportDirBuf_, sizeof(exportDirBuf_), f.path);
			break;
		}
		case DeferredDialogRequest::BROWSE_SETTINGS_PROJECT_DIR:
		{
			const FileDialogResult f = FileDialog::selectFolder(loc.get("settings.default_project_dir"), settingsDefaultProjBuf_, nativeWindowHandle());
			if (f.accepted && !f.path.empty())
			{
				copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), f.path);
				settings_.data().defaultProjectDir = f.path;
				settings_.save();
			}
			break;
		}
		case DeferredDialogRequest::BROWSE_SETTINGS_EXPORT_DIR:
		{
			const FileDialogResult f = FileDialog::selectFolder(loc.get("settings.default_export_dir"), settingsDefaultExportBuf_, nativeWindowHandle());
			if (f.accepted && !f.path.empty())
			{
				copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), f.path);
				settings_.data().defaultExportDir = f.path;
				syncExportBufferFromSettings();
				settings_.save();
			}
			break;
		}
		case DeferredDialogRequest::CAPTURE_SCREENSHOT_PNG:
		{
			std::vector<FileFilter> pngFilters = {
				{ "PNG Image (*.png)", "*.png" },
				{ "All Files (*.*)",   "*.*"   }
			};
			const FileDialogResult f = FileDialog::saveFile(loc.get("render.capture_png"), pngFilters, "viewport_capture.png", session_.projectDir(), nativeWindowHandle());
			if (f.accepted && !f.path.empty() && pipeline_.finalRT().isValid())
			{
				nvrhi::CommandListHandle capCmd = rhi_.device()->createCommandList();
				if (Renderer2D::saveRenderTargetPNG(rhi_.device(), capCmd.Get(), pipeline_.finalRT(), f.path))
					captureFeedbackMsg_ = loc.get("render.rec_status") + f.path;
			}
			break;
		}
		case DeferredDialogRequest::RECORD_VIDEO_AVI:
		{
			std::vector<FileFilter> aviFilters = {
				{ "AVI Video (*.avi)", "*.avi" },
				{ "All Files (*.*)",   "*.*"   }
			};
			const FileDialogResult f = FileDialog::saveFile(loc.get("render.rec_start_avi"), aviFilters, "verya_capture.avi", session_.projectDir(), nativeWindowHandle());
			if (f.accepted && !f.path.empty() && pipeline_.finalRT().isValid())
			{
				if (videoRecorder_.start(f.path, pipeline_.finalRT().width(), pipeline_.finalRT().height(), 30, RecordingFormat::MJPEG_AVI))
					captureFeedbackMsg_.clear();
			}
			break;
		}
		case DeferredDialogRequest::RECORD_PNG_SEQ_DIR:
		{
			const FileDialogResult f = FileDialog::selectFolder(loc.get("render.rec_start_png"), session_.projectDir(), nativeWindowHandle());
			if (f.accepted && !f.path.empty() && pipeline_.finalRT().isValid())
			{
				if (videoRecorder_.start(f.path, pipeline_.finalRT().width(), pipeline_.finalRT().height(), 30, RecordingFormat::PNG_SEQUENCE))
					captureFeedbackMsg_.clear();
			}
			break;
		}
		case DeferredDialogRequest::NONE:
			break;
	}

	// Reset clock delta after modal pause
	(void)clock_.tick();
}

void EditorApp::syncExportBufferFromSettings()
{
	const std::string &defExp = settings_.data().defaultExportDir;
	if (defExp.empty())
		return;
	copyToBuffer(exportDirBuf_, sizeof(exportDirBuf_), defExp);
}

void EditorApp::enableFullTitleBarDockDrag()
{
	ImGuiWindow *win = ImGui::GetCurrentWindow();
	if (!win || !win->DockNode || !win->DockNode->TabBar)
		return;
	ImGuiWindow *hostWin = win->DockNode->HostWindow;
	if (!hostWin)
		return;
	const ImGuiID titleBarId = hostWin->GetID("#TITLEBAR");
	if (ImGui::GetActiveID() == titleBarId && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f))
		ImGui::StartMouseMovingWindowOrNode(win, win->DockNode, true);
}

void EditorApp::drawPanelBlankContextMenu(const std::string &moduleId, const std::function<void()> &extraItems)
{
	auto &loc = Localization::instance();
	if (ImGui::BeginPopupContextWindow(("##PanelBlankCtx_" + moduleId).c_str(), ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
	{
		if (extraItems)
		{
			extraItems();
			ImGui::Separator();
		}
		if (ImGui::MenuItem(loc.get("ctx.close_panel").c_str()))
		{
			moduleRegistry_.setVisible(moduleId, false);
			saveModuleVisibilitySettings();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::openDeleteProjectModal(const std::string &name, const std::string &path)
{
	deleteProjName_ = name;
	deleteProjPath_ = path;
	deleteProjError_.clear();
	showDeleteProjModal_ = true;
	openDeleteProjPopup_ = true;
}

void EditorApp::openDeleteEntityModal(Entity entity)
{
	if (!entity.isValid() || !session_.scene().registry().isAlive(entity))
		return;
	const auto *tag = session_.scene().registry().tryGet<TagComponent>(entity);
	deleteEntityTarget_ = entity;
	deleteEntityName_ = tag ? tag->name : Localization::instance().get("common.entity");
	showDeleteEntityModal_ = true;
	openDeleteEntityPopup_ = true;
}

void EditorApp::openAddScriptModal(Entity entity)
{
	if (!entity.isValid() || !session_.scene().registry().isAlive(entity))
		return;
	addScriptTarget_ = entity;
	const auto *sc = session_.scene().registry().tryGet<ScriptComponent>(entity);
	copyToBuffer(addScriptPathBuf_, sizeof(addScriptPathBuf_), (sc && !sc->script.pathHint.empty()) ? sc->script.pathHint : "scripts/controller.lua");
	showAddScriptModal_ = true;
	openAddScriptPopup_ = true;
}

void EditorApp::renderEntityContextMenuItems(const std::string &scope, Entity target)
{
	if (target.isValid())
		session_.setSelectedEntity(target);
	auto &loc = Localization::instance();
	const auto items = contextMenuRegistry_.items(scope);
	for (const ContextMenuItem &item : items)
	{
		if (item.isVisible && !item.isVisible())
			continue;
		if (item.separatorBefore)
			ImGui::Separator();
		const bool enabled = !item.isEnabled || item.isEnabled();
		if (item.id == "add_script" && ImGui::BeginMenu(loc.get("ctx.change_type").c_str(), enabled))
		{
			struct PresetEntry
			{
				const char *preset;
				const char *labelKey;
			};
			static constexpr PresetEntry kPresets[] = {
				{ "Empty",           "type.empty"            },
				{ "Sprite",          "type.sprite"           },
				{ "Light2D",         "type.light2d"          },
				{ "Camera2D",        "type.camera2d"         },
				{ "Text2D",          "type.text2d"           },
				{ "AudioSource2D",   "type.audio_source2d"   },
				{ "ParticleEmitter", "type.particle_emitter" },
				{ "Tilemap",         "type.tilemap"          },
				{ "UIElement",       "type.ui_element"       }
			};
			for (const PresetEntry &pe : kPresets)
			{
				if (ImGui::MenuItem(loc.get(pe.labelKey).c_str()))
					session_.changeEntityType(target, pe.preset);
			}
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem(loc.get(item.labelKey).c_str(), nullptr, false, enabled))
		{
			if (item.onTrigger)
				item.onTrigger();
		}
	}
}

std::vector<Entity> EditorApp::collectWorldEntitiesAt(const Vec2 &worldClick) const
{
	std::vector<std::pair<int32, Entity>> hits;
	const auto &reg = session_.scene().registry();
	reg.each<Transform2DComponent>([&](Entity ent, const Transform2DComponent &tr) {
		if (const auto *tag = reg.tryGet<TagComponent>(ent))
		{
			if (!tag->active)
				return;
		}
		const auto *wt = reg.tryGet<WorldTransform2DComponent>(ent);
		if (wt && !wt->activeInHierarchy)
			return;

		const Vec2 pos = wt ? wt->position : tr.position;
		const float rotDeg = wt ? wt->rotationDeg : tr.rotationDeg;
		const Vec2 scl = wt ? wt->scale : tr.scale;

		Vec2 halfSize(24.0f, 24.0f);
		int32 orderScore = 0;
		if (const auto *spr = reg.tryGet<SpriteComponent>(ent))
		{
			halfSize = spr->size * 0.5f;
			orderScore = static_cast<int32>(spr->layer) * 10000 + static_cast<int32>(spr->depth);
		}
		halfSize.x *= std::max(0.05f, std::abs(scl.x));
		halfSize.y *= std::max(0.05f, std::abs(scl.y));

		const Vec2 delta = worldClick - pos;
		const float rad = -rotDeg * DEG_TO_RAD;
		const float c = std::cos(rad);
		const float s = std::sin(rad);
		const Vec2 localHit(delta.x * c - delta.y * s, delta.x * s + delta.y * c);
		if (std::abs(localHit.x) <= halfSize.x && std::abs(localHit.y) <= halfSize.y)
			hits.emplace_back(orderScore, ent);
	});

	std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) {
		if (a.first != b.first)
			return a.first > b.first;
		return a.second.raw() > b.second.raw();
	});

	std::vector<Entity> result;
	result.reserve(hits.size());
	for (const auto &h : hits)
		result.push_back(h.second);
	return result;
}

void EditorApp::drawViewportRulersAndGrid(const Vec2 &imgMin, const Vec2 &avail, const Vec2 &fbScale)
{
	if (!settings_.data().showViewportGrid)
		return;

	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 clipMax(imgMin.x + avail.x, imgMin.y + avail.y);
	dl->PushClipRect(ImVec2(imgMin.x, imgMin.y), clipMax, true);

	const Rectf bounds = editorCamera_.worldBounds();
	const float majorStep = computeNiceGridStep(96.0f / std::max(0.05f, editorCamera_.zoom()));
	const float invSx = fbScale.x > 0.0f ? (1.0f / fbScale.x) : 1.0f;
	const float invSy = fbScale.y > 0.0f ? (1.0f / fbScale.y) : 1.0f;
	const float pixelsPerUnitX = editorCamera_.zoom() * invSx;
	const float pixelsPerUnitY = editorCamera_.zoom() * invSy;
	const float centerScreenX = imgMin.x + avail.x * 0.5f;
	const float centerScreenY = imgMin.y + avail.y * 0.5f;

	auto worldXToScreen = [&](float wx) {
		return centerScreenX + (wx - editorCamera_.position().x) * pixelsPerUnitX;
	};
	auto worldYToScreen = [&](float wy) {
		return centerScreenY - (wy - editorCamera_.position().y) * pixelsPerUnitY;
	};

	const bool isLight = (settings_.data().theme == EditorTheme::LIGHT_STUDIO);
	const ImU32 minorGridCol = isLight ? IM_COL32(60, 75, 95, 28) : IM_COL32(190, 210, 240, 22);
	const ImU32 axisXCol = IM_COL32(210, 78, 78, 130);
	const ImU32 axisYCol = IM_COL32(72, 185, 98, 130);

	// Square world grid (identical X/Y major step & 1:1 orthographic aspect ratio)
	const int minX = static_cast<int>(std::floor(bounds.x / majorStep)) - 1;
	const int maxX = static_cast<int>(std::ceil((bounds.x + bounds.w) / majorStep)) + 1;
	const int minY = static_cast<int>(std::floor(bounds.y / majorStep)) - 1;
	const int maxY = static_cast<int>(std::ceil((bounds.y + bounds.h) / majorStep)) + 1;

	for (int gx = minX; gx <= maxX; ++gx)
	{
		const float wx = gx * majorStep;
		const float sx = worldXToScreen(wx);
		dl->AddLine(ImVec2(sx, imgMin.y), ImVec2(sx, clipMax.y), (gx == 0) ? axisYCol : minorGridCol, (gx == 0) ? 1.5f : 1.0f);
	}
	for (int gy = minY; gy <= maxY; ++gy)
	{
		const float wy = gy * majorStep;
		const float sy = worldYToScreen(wy);
		dl->AddLine(ImVec2(imgMin.x, sy), ImVec2(clipMax.x, sy), (gy == 0) ? axisXCol : minorGridCol, (gy == 0) ? 1.5f : 1.0f);
	}

	// Vernier-caliper Top & Left Rulers
	const float rulerSize = 20.0f * appliedUiScale_;
	const ImU32 rulerBg = isLight ? IM_COL32(226, 232, 242, 235) : IM_COL32(22, 26, 34, 230);
	const ImU32 rulerBorder = isLight ? IM_COL32(165, 175, 192, 255) : IM_COL32(62, 72, 92, 255);
	const ImU32 tickCol = isLight ? IM_COL32(55, 65, 82, 230) : IM_COL32(185, 196, 214, 220);
	const ImU32 textCol = isLight ? IM_COL32(30, 35, 46, 255) : IM_COL32(215, 224, 238, 245);

	dl->AddRectFilled(ImVec2(imgMin.x, imgMin.y), ImVec2(clipMax.x, imgMin.y + rulerSize), rulerBg);
	dl->AddRectFilled(ImVec2(imgMin.x, imgMin.y), ImVec2(imgMin.x + rulerSize, clipMax.y), rulerBg);
	dl->AddLine(ImVec2(imgMin.x, imgMin.y + rulerSize), ImVec2(clipMax.x, imgMin.y + rulerSize), rulerBorder, 1.0f);
	dl->AddLine(ImVec2(imgMin.x + rulerSize, imgMin.y), ImVec2(imgMin.x + rulerSize, clipMax.y), rulerBorder, 1.0f);

	const int subDiv = 5;
	for (int gx = minX; gx <= maxX; ++gx)
	{
		for (int sub = 0; sub < subDiv; ++sub)
		{
			const float wx = (gx + static_cast<float>(sub) / subDiv) * majorStep;
			const float sx = worldXToScreen(wx);
			if (sx < imgMin.x + rulerSize || sx > clipMax.x)
				continue;
			const bool isMajor = (sub == 0);
			const float tickH = isMajor ? (rulerSize * 0.52f) : (rulerSize * 0.24f);
			dl->AddLine(ImVec2(sx, imgMin.y + rulerSize - tickH), ImVec2(sx, imgMin.y + rulerSize), tickCol, isMajor ? 1.3f : 1.0f);
			if (isMajor)
			{
				char numBuf[24] = {};
				std::snprintf(numBuf, sizeof(numBuf), "%.0f", wx);
				dl->AddText(ImVec2(sx + 3.0f, imgMin.y + 2.0f), textCol, numBuf);
			}
		}
	}

	for (int gy = minY; gy <= maxY; ++gy)
	{
		for (int sub = 0; sub < subDiv; ++sub)
		{
			const float wy = (gy + static_cast<float>(sub) / subDiv) * majorStep;
			const float sy = worldYToScreen(wy);
			if (sy < imgMin.y + rulerSize || sy > clipMax.y)
				continue;
			const bool isMajor = (sub == 0);
			const float tickW = isMajor ? (rulerSize * 0.52f) : (rulerSize * 0.24f);
			dl->AddLine(ImVec2(imgMin.x + rulerSize - tickW, sy), ImVec2(imgMin.x + rulerSize, sy), tickCol, isMajor ? 1.3f : 1.0f);
			if (isMajor)
			{
				char numBuf[24] = {};
				std::snprintf(numBuf, sizeof(numBuf), "%.0f", wy);
				dl->AddText(ImVec2(imgMin.x + 2.0f, sy + 2.0f), textCol, numBuf);
			}
		}
	}

	// Live mouse cursor vernier markers on both rulers
	const ImVec2 mp = ImGui::GetIO().MousePos;
	if (mp.x >= imgMin.x + rulerSize && mp.x <= clipMax.x && mp.y >= imgMin.y + rulerSize && mp.y <= clipMax.y)
	{
		const ImU32 accCol = ImGui::ColorConvertFloat4ToU32(toImVec4(accentColor_));
		dl->AddLine(ImVec2(mp.x, imgMin.y), ImVec2(mp.x, imgMin.y + rulerSize), accCol, 1.8f);
		dl->AddLine(ImVec2(imgMin.x, mp.y), ImVec2(imgMin.x + rulerSize, mp.y), accCol, 1.8f);
	}

	dl->PopClipRect();
}

void EditorApp::drawViewportGizmoOverlay(const Vec2 &imgMin, const Vec2 &avail, const Vec2 &fbScale)
{
	const Entity sel = session_.selectedEntity();
	if (!sel.isValid() || !session_.scene().registry().isAlive(sel))
		return;
	const auto *tr = session_.scene().registry().tryGet<Transform2DComponent>(sel);
	if (!tr)
		return;

	const auto *wt = session_.scene().registry().tryGet<WorldTransform2DComponent>(sel);
	const Vec2 worldPos = wt ? wt->position : tr->position;
	const float invSx = fbScale.x > 0.0f ? (1.0f / fbScale.x) : 1.0f;
	const float invSy = fbScale.y > 0.0f ? (1.0f / fbScale.y) : 1.0f;
	const ImVec2 center(
	    imgMin.x + avail.x * 0.5f + (worldPos.x - editorCamera_.position().x) * editorCamera_.zoom() * invSx,
	    imgMin.y + avail.y * 0.5f - (worldPos.y - editorCamera_.position().y) * editorCamera_.zoom() * invSy);

	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->PushClipRect(ImVec2(imgMin.x, imgMin.y), ImVec2(imgMin.x + avail.x, imgMin.y + avail.y), true);

	const float arm = 42.0f * appliedUiScale_;
	const ImU32 colX = IM_COL32(235, 82, 82, 240);
	const ImU32 colY = IM_COL32(82, 210, 110, 240);
	const ImU32 colAcc = ImGui::ColorConvertFloat4ToU32(toImVec4(accentColor_));

	if (toolMode_ == ViewportToolMode::MOVE)
	{
		dl->AddLine(center, ImVec2(center.x + arm, center.y), colX, 2.2f);
		dl->AddTriangleFilled(ImVec2(center.x + arm + 7.0f, center.y), ImVec2(center.x + arm - 2.0f, center.y - 4.5f), ImVec2(center.x + arm - 2.0f, center.y + 4.5f), colX);
		dl->AddLine(center, ImVec2(center.x, center.y - arm), colY, 2.2f);
		dl->AddTriangleFilled(ImVec2(center.x, center.y - arm - 7.0f), ImVec2(center.x - 4.5f, center.y - arm + 2.0f), ImVec2(center.x + 4.5f, center.y - arm + 2.0f), colY);
		dl->AddCircleFilled(center, 4.5f * appliedUiScale_, colAcc);
	}
	else if (toolMode_ == ViewportToolMode::ROTATE)
	{
		dl->AddCircle(center, arm, colAcc, 36, 2.2f);
		const float rad = -tr->rotationDeg * DEG_TO_RAD;
		dl->AddLine(center, ImVec2(center.x + std::cos(rad) * arm, center.y + std::sin(rad) * arm), colX, 2.0f);
	}
	else if (toolMode_ == ViewportToolMode::SCALE)
	{
		dl->AddLine(center, ImVec2(center.x + arm, center.y), colX, 2.0f);
		dl->AddRectFilled(ImVec2(center.x + arm - 4.0f, center.y - 4.0f), ImVec2(center.x + arm + 4.0f, center.y + 4.0f), colX);
		dl->AddLine(center, ImVec2(center.x, center.y - arm), colY, 2.0f);
		dl->AddRectFilled(ImVec2(center.x - 4.0f, center.y - arm - 4.0f), ImVec2(center.x + 4.0f, center.y - arm + 4.0f), colY);
	}
	else // SHEAR
	{
		const float h = arm * 0.72f;
		dl->AddQuad(
		    ImVec2(center.x - h + 8.0f, center.y - h),
		    ImVec2(center.x + h + 8.0f, center.y - h),
		    ImVec2(center.x + h - 8.0f, center.y + h),
		    ImVec2(center.x - h - 8.0f, center.y + h),
		    colAcc, 2.0f);
	}

	dl->PopClipRect();
}

bool EditorApp::drawEyeIconButton(const char *id, bool visible, float heightPx, const char *tooltip)
{
	const ImVec2 btnSize(heightPx, heightPx);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
	const bool clicked = ImGui::Button(id, btnSize);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar();

	if (ImGui::IsItemHovered() && tooltip && tooltip[0] != '\0')
		ImGui::SetTooltip("%s", tooltip);

	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 bmin = ImGui::GetItemRectMin();
	const ImVec2 bmax = ImGui::GetItemRectMax();
	const ImVec2 c((bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f);
	const float rx = (bmax.x - bmin.x) * 0.38f;
	const float ry = (bmax.y - bmin.y) * 0.24f;
	const ImU32 col = visible ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled);

	if (visible)
	{
		dl->AddBezierCubic(
		    ImVec2(c.x - rx, c.y),
		    ImVec2(c.x - rx * 0.45f, c.y - ry * 1.45f),
		    ImVec2(c.x + rx * 0.45f, c.y - ry * 1.45f),
		    ImVec2(c.x + rx, c.y), col, 1.4f);
		dl->AddBezierCubic(
		    ImVec2(c.x - rx, c.y),
		    ImVec2(c.x - rx * 0.45f, c.y + ry * 1.45f),
		    ImVec2(c.x + rx * 0.45f, c.y + ry * 1.45f),
		    ImVec2(c.x + rx, c.y), col, 1.4f);
		dl->AddCircleFilled(c, std::max(2.0f, ry * 0.65f), ImGui::ColorConvertFloat4ToU32(toImVec4(accentColor_)));
	}
	else
	{
		dl->AddBezierCubic(
		    ImVec2(c.x - rx, c.y),
		    ImVec2(c.x - rx * 0.45f, c.y + ry * 1.15f),
		    ImVec2(c.x + rx * 0.45f, c.y + ry * 1.15f),
		    ImVec2(c.x + rx, c.y), col, 1.4f);
		dl->AddLine(ImVec2(c.x - rx * 0.85f, c.y + ry * 1.0f), ImVec2(c.x + rx * 0.85f, c.y - ry * 1.0f), col, 1.4f);
	}
	return clicked;
}

void EditorApp::drawProjectManager()
{
	auto &loc = Localization::instance();
	const ImGuiViewport *vp = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(vp->WorkPos);
	ImGui::SetNextWindowSize(vp->WorkSize);

	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28.0f * appliedUiScale_, 22.0f * appliedUiScale_));
	if (ImGui::Begin("##ProjectManagerRoot", nullptr, flags))
	{
		// Top Brand Header + Settings Gear Button
		const float headerH = 54.0f * appliedUiScale_;
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const ImVec2 cur = ImGui::GetCursorScreenPos();
		const float badgeSz = 38.0f * appliedUiScale_;
		dl->AddRectFilled(cur, ImVec2(cur.x + badgeSz, cur.y + badgeSz), ImGui::GetColorU32(toImVec4(accentColor_)), 8.0f * appliedUiScale_);
		dl->AddTriangleFilled(
		    ImVec2(cur.x + badgeSz * 0.25f, cur.y + badgeSz * 0.25f),
		    ImVec2(cur.x + badgeSz * 0.78f, cur.y + badgeSz * 0.25f),
		    ImVec2(cur.x + badgeSz * 0.515f, cur.y + badgeSz * 0.78f),
		    IM_COL32(255, 255, 255, 235));

		ImGui::Dummy(ImVec2(badgeSz + 10.0f * appliedUiScale_, badgeSz));
		ImGui::SameLine();
		ImGui::BeginGroup();
		ImGui::TextUnformatted(loc.get("launcher.title").c_str());
		ImGui::TextDisabled("%s  |  v%s", loc.get("launcher.subtitle").c_str(), session_.version().c_str());
		ImGui::EndGroup();

		const std::string settingsLabel = loc.get("menu.settings");
		const float settingsBtnW = ImGui::CalcTextSize(settingsLabel.c_str()).x + 26.0f * appliedUiScale_;
		const float headerRightX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		ImGui::SameLine(std::max(100.0f, headerRightX - settingsBtnW));
		if (ImGui::Button(settingsLabel.c_str(), ImVec2(settingsBtnW, 34.0f * appliedUiScale_)))
		{
			copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
			copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
			shortcutErrorMsg_.clear();
			showSettingsModal_ = true;
			openSettingsPopup_ = true;
		}

		ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), headerH + 22.0f * appliedUiScale_));
		ImGui::Separator();
		ImGui::Spacing();

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		const float leftWidth = std::clamp(avail.x * 0.34f, 260.0f * appliedUiScale_, 420.0f * appliedUiScale_);

		// Left Column: Primary Actions
		if (ImGui::BeginChild("LauncherActions", ImVec2(leftWidth, avail.y), true))
		{
			ImGui::TextUnformatted(loc.get("launcher.quick_actions").c_str());
			ImGui::Separator();
			ImGui::Spacing();

			const float btnH = 40.0f * appliedUiScale_;
			pushAccentButtonStyle(accentColor_);
			if (ImGui::Button(loc.get("action.new_project").c_str(), ImVec2(-1.0f, btnH)))
				requestGuardedAction(PendingAction::NEW_PROJECT);
			popAccentButtonStyle();
			ImGui::TextWrapped("%s", loc.get("launcher.new_project_desc").c_str());

			ImGui::Spacing();
			ImGui::Spacing();
			if (ImGui::Button(loc.get("action.open_project").c_str(), ImVec2(-1.0f, btnH)))
				requestGuardedAction(PendingAction::OPEN_PROJECT_DIALOG);
			ImGui::TextWrapped("%s", loc.get("launcher.open_project_desc").c_str());

			if (!launcherError_.empty())
			{
				ImGui::Spacing();
				ImGui::Separator();
				ImGui::Spacing();
				ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
				ImGui::TextWrapped("%s", launcherError_.c_str());
				ImGui::PopStyleColor();
			}
		}
		ImGui::EndChild();

		ImGui::SameLine();

		// Right Column: Recent Projects List
		if (ImGui::BeginChild("LauncherRecent", ImVec2(0.0f, avail.y), true))
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(loc.get("launcher.recent_projects").c_str());

			const float cleanBtnW = ImGui::CalcTextSize(loc.get("launcher.clean_missing").c_str()).x + 28.0f * appliedUiScale_;
			const float recentRightX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
			ImGui::SameLine(std::max(160.0f, recentRightX - cleanBtnW));
			if (ImGui::Button(loc.get("launcher.clean_missing").c_str(), ImVec2(cleanBtnW, 0.0f)))
			{
				settings_.pruneInvalidRecentProjects();
				settings_.save();
			}

			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##RecentSearch", loc.get("launcher.search_recent").c_str(), recentSearchBuf_, sizeof(recentSearchBuf_));
			ImGui::Separator();

			const auto &recent = settings_.data().recentProjects;
			if (recent.empty())
			{
				ImGui::Spacing();
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				ImGui::TextWrapped("%s", loc.get("launcher.no_recent").c_str());
				ImGui::PopStyleColor();
			}
			else
			{
				ImGui::BeginChild("RecentCardsScroll", ImVec2(0.0f, 0.0f), false);
				std::string pendingRemove;
				std::string pendingDeletePath;
				std::string pendingDeleteName;
				std::string pendingMissingPath;
				std::string pendingMissingName;
				std::string pendingOpen;

				for (size_t i = 0; i < recent.size(); ++i)
				{
					const RecentProjectEntry &entry = recent[i];
					if (recentSearchBuf_[0] != '\0' && entry.name.find(recentSearchBuf_) == std::string::npos && entry.path.find(recentSearchBuf_) == std::string::npos)
						continue;

					const bool valid = EditorSettings::isProjectValid(entry.path);
					ImGui::PushID(static_cast<int>(i));

					const float lineH = ImGui::GetTextLineHeightWithSpacing();
					const float cardPadY = ImGui::GetStyle().WindowPadding.y;
					const float cardH = lineH * 3.0f + cardPadY * 2.0f + 4.0f;
					if (ImGui::BeginChild("Card", ImVec2(0.0f, cardH), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
					{
						const float removeW = ImGui::CalcTextSize(loc.get("action.remove").c_str()).x + 20.0f * appliedUiScale_;
						const float delW = valid ? (ImGui::CalcTextSize(loc.get("action.delete").c_str()).x + 20.0f * appliedUiScale_) : 0.0f;
						const float rightButtonsW = removeW + (valid ? (delW + ImGui::GetStyle().ItemSpacing.x) : 0.0f);
						const float clickW = std::max(80.0f, ImGui::GetContentRegionAvail().x - rightButtonsW - ImGui::GetStyle().ItemSpacing.x);

						if (ImGui::BeginChild("CardInfo", ImVec2(clickW, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground))
						{
							const ImVec2 infoSize = ImGui::GetContentRegionAvail();
							if (ImGui::Selectable("##OpenCard", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(infoSize.x, std::max(lineH * 2.0f, infoSize.y))))
							{
								if (valid)
									pendingOpen = entry.path;
								else
								{
									pendingMissingPath = entry.path;
									pendingMissingName = entry.name;
								}
							}
							if (ImGui::IsItemHovered())
								ImGui::SetTooltip("%s\n%s", entry.name.c_str(), entry.path.c_str());

							ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
							ImGui::TextUnformatted(entry.name.c_str());
							ImGui::SameLine();
							ImGui::PushStyleColor(ImGuiCol_Text, valid ? toImVec4(successColor_) : toImVec4(dangerColor_));
							ImGui::Text("[%s]", loc.get(valid ? "launcher.valid" : "launcher.missing").c_str());
							ImGui::PopStyleColor();

							ImGui::TextDisabled("%s", entry.path.c_str());
							if (!entry.lastOpenedDisplay.empty())
								ImGui::TextDisabled("%s: %s", loc.get("launcher.last_opened").c_str(), entry.lastOpenedDisplay.c_str());
						}
						ImGui::EndChild();

						ImGui::SameLine();
						ImGui::SetCursorPosY(std::max(cardPadY, (cardH - ImGui::GetFrameHeight()) * 0.5f));
						if (valid)
						{
							ImGui::PushStyleColor(ImGuiCol_ButtonHovered, toImVec4(dangerColor_));
							if (ImGui::Button(loc.get("action.delete").c_str(), ImVec2(delW, 0.0f)))
							{
								pendingDeletePath = entry.path;
								pendingDeleteName = entry.name;
							}
							ImGui::PopStyleColor();
							ImGui::SameLine();
						}
						if (ImGui::Button(loc.get("action.remove").c_str(), ImVec2(removeW, 0.0f)))
							pendingRemove = entry.path;
					}
					ImGui::EndChild();
					ImGui::PopID();
				}
				ImGui::EndChild();

				if (!pendingRemove.empty())
				{
					settings_.removeRecentProject(pendingRemove);
					settings_.save();
				}
				if (!pendingDeletePath.empty())
					openDeleteProjectModal(pendingDeleteName, pendingDeletePath);
				if (!pendingMissingPath.empty())
				{
					missingProjPath_ = pendingMissingPath;
					missingProjName_ = pendingMissingName;
					showMissingProjModal_ = true;
					openMissingProjPopup_ = true;
				}
				if (!pendingOpen.empty())
					requestGuardedAction(PendingAction::OPEN_PROJECT_PATH, pendingOpen);
			}
		}
		ImGui::EndChild();
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void EditorApp::drawMenuBar()
{
	auto &loc = Localization::instance();
	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu(loc.get("menu.file").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.new_project").c_str()))
				requestGuardedAction(PendingAction::NEW_PROJECT);
			if (ImGui::MenuItem(loc.get("action.open_project").c_str()))
				requestGuardedAction(PendingAction::OPEN_PROJECT_DIALOG);
			if (ImGui::MenuItem(loc.get("project.delete_current").c_str(), nullptr, false, session_.hasProject()))
				openDeleteProjectModal(session_.projectName(), session_.projectDir());
			if (ImGui::MenuItem(loc.get("action.return_launcher").c_str()))
				requestGuardedAction(PendingAction::RETURN_TO_LAUNCHER);
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("action.new_scene").c_str()))
				requestGuardedAction(PendingAction::NEW_SCENE);
			if (ImGui::MenuItem(loc.get("action.open_scene").c_str()))
				requestGuardedAction(PendingAction::OPEN_SCENE_DIALOG);
			if (ImGui::MenuItem(loc.get("action.save_scene").c_str(), "Ctrl+S", false, session_.hasProject()))
			{
				if (session_.saveScene())
					updateWindowTitle();
			}
			if (ImGui::MenuItem(loc.get("action.save_scene_as").c_str(), nullptr, false, session_.hasProject()))
				pendingDialog_ = DeferredDialogRequest::SAVE_SCENE_AS;
			if (ImGui::MenuItem(loc.get("action.rename_scene").c_str()))
			{
				copyToBuffer(renameSceneNameBuf_, sizeof(renameSceneNameBuf_), session_.scene().name());
				renameSceneError_.clear();
				showRenameSceneModal_ = true;
				openRenameScenePopup_ = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("menu.export").c_str(), nullptr, false, session_.hasProject()))
			{
				syncExportBufferFromSettings();
				exportStatus_.clear();
				showExportModal_ = true;
				openExportPopup_ = true;
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(loc.get("menu.edit").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.undo").c_str(), "Ctrl+Z", false, session_.commandBus().canUndo()))
				session_.undo();
			if (ImGui::MenuItem(loc.get("action.redo").c_str(), "Ctrl+Y", false, session_.commandBus().canRedo()))
				session_.redo();
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(loc.get("menu.view").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.fullscreen").c_str(), "F11", window_.isFullscreen()))
				window_.toggleFullscreen();
			if (ImGui::MenuItem(loc.get("action.reset_layout").c_str()))
			{
				moduleRegistry_.resetDefaults();
				saveModuleVisibilitySettings();
				resetDockRequested_ = true;
			}
			ImGui::Separator();
			for (const EditorModuleDescriptor &m : moduleRegistry_.modules())
			{
				bool vis = moduleRegistry_.isVisible(m.id);
				if (ImGui::MenuItem(loc.get(m.titleKey).c_str(), nullptr, &vis))
				{
					moduleRegistry_.setVisible(m.id, vis);
					saveModuleVisibilitySettings();
				}
			}
			ImGui::EndMenu();
		}
		// Plain-text Settings entry next to File / Edit / View (Stage 1)
		if (ImGui::MenuItem(loc.get("menu.settings").c_str()))
		{
			copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
			copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
			shortcutErrorMsg_.clear();
			showSettingsModal_ = true;
			openSettingsPopup_ = true;
		}

		// Horizontally center playback controls (Play/Pause, Stop, Step)
		const bool isPlaying = (session_.playState() == PlayState::PLAYING);
		const std::string &primaryLbl = loc.get(isPlaying ? "action.pause" : "action.play");
		const std::string &stopLbl = loc.get("action.stop");
		const std::string &stepLbl = loc.get("action.step");
		const float padX = ImGui::GetStyle().FramePadding.x * 2.0f;
		const float gapX = ImGui::GetStyle().ItemSpacing.x;
		const float groupW = (ImGui::CalcTextSize(primaryLbl.c_str()).x + padX) + (ImGui::CalcTextSize(stopLbl.c_str()).x + padX) + (ImGui::CalcTextSize(stepLbl.c_str()).x + padX) + gapX * 2.0f;
		const float barW = ImGui::GetWindowWidth();
		const float centerStartX = std::max(ImGui::GetCursorPosX() + 12.0f, (barW - groupW) * 0.5f);
		ImGui::SetCursorPosX(centerStartX);

		if (!isPlaying)
		{
			pushAccentButtonStyle(successColor_);
			if (ImGui::Button(primaryLbl.c_str()))
				session_.play();
			popAccentButtonStyle();
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.44f, 0.14f, 1.0f));
			if (ImGui::Button(primaryLbl.c_str()))
				session_.pause();
			ImGui::PopStyleColor();
		}
		if (ImGui::Button(stopLbl.c_str()))
			session_.stop();
		if (ImGui::Button(stepLbl.c_str()))
			session_.stepSimulation(1.0f / 60.0f);

		char statusBuf[192] = {};
		std::snprintf(statusBuf, sizeof(statusBuf), loc.get("status.scene").c_str(), session_.scene().name().c_str(), clock_.fps());
		const float statusW = ImGui::CalcTextSize(statusBuf).x + 12.0f * appliedUiScale_;
		const float statusRightX = barW - statusW;
		if (statusRightX > ImGui::GetCursorPosX() + 12.0f)
		{
			ImGui::SetCursorPosX(statusRightX);
			ImGui::TextDisabled("%s", statusBuf);
		}
		ImGui::EndMainMenuBar();
	}
}

void EditorApp::drawViewportPanel()
{
	if (!moduleRegistry_.isVisible("viewport"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.viewport") + "###Viewport";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();

		const ImVec2 fullAvail = ImGui::GetContentRegionAvail();
		const bool twoRowToolbar = (fullAvail.x < 760.0f * appliedUiScale_);
		const float toolbarH = (twoRowToolbar ? (ImGui::GetFrameHeightWithSpacing() * 2.0f + 12.0f * appliedUiScale_) : (ImGui::GetFrameHeightWithSpacing() + 8.0f * appliedUiScale_));
		const ImVec2 canvasAvail(fullAvail.x, std::max(32.0f, fullAvail.y - toolbarH));
		if (canvasAvail.x > 16.0f && canvasAvail.y > 16.0f)
		{
			const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
			const float sx = fbScale.x > 0.0f ? fbScale.x : 1.0f;
			const float sy = fbScale.y > 0.0f ? fbScale.y : 1.0f;
			desiredVpW_ = std::clamp(static_cast<uint32>(std::ceil(canvasAvail.x * sx)), 64u, 8192u);
			desiredVpH_ = std::clamp(static_cast<uint32>(std::ceil(canvasAvail.y * sy)), 64u, 8192u);
		}

		nvrhi::ITexture *dispTex = applyDebugViewToViewport_
		    ? pipeline_.debugViewTexture(renderDebugView_)
		    : pipeline_.finalRT().colorTexture();
		if (!dispTex)
			dispTex = pipeline_.finalRT().colorTexture();

		if (canvasAvail.x > 4.0f && canvasAvail.y > 4.0f && dispTex)
		{
			const ImVec2 imgMin = ImGui::GetCursorScreenPos();
			const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
			ImGui::Image(reinterpret_cast<ImTextureID>(dispTex), canvasAvail);
			const bool imgHovered = ImGui::IsItemHovered();

			drawViewportRulersAndGrid(Vec2(imgMin.x, imgMin.y), Vec2(canvasAvail.x, canvasAvail.y), Vec2(fbScale.x, fbScale.y));
			drawViewportGizmoOverlay(Vec2(imgMin.x, imgMin.y), Vec2(canvasAvail.x, canvasAvail.y), Vec2(fbScale.x, fbScale.y));

			if (imgHovered)
			{
				const float wheel = ImGui::GetIO().MouseWheel;
				if (wheel != 0.0f)
					editorCamera_.setZoom(std::clamp(editorCamera_.zoom() * (1.0f + wheel * 0.1f), 0.1f, 10.0f));

				const ImVec2 mp = ImGui::GetIO().MousePos;
				const Vec2 worldPos = editorCamera_.screenToWorld(Vec2((mp.x - imgMin.x) * fbScale.x, (mp.y - imgMin.y) * fbScale.y));

				// Middle drag always pans screen cleanly; Left drag manipulates active gizmo/entity or pans empty canvas
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					gizmoDragging_ = false;
					const Entity sel = session_.selectedEntity();
					if (sel.isValid() && session_.scene().registry().isAlive(sel))
					{
						if (auto *tr = session_.scene().registry().tryGet<Transform2DComponent>(sel))
						{
							const auto hits = collectWorldEntitiesAt(worldPos);
							if (std::find(hits.begin(), hits.end(), sel) != hits.end())
							{
								gizmoDragging_ = true;
								gizmoDragStartWorld_ = worldPos;
								gizmoStartTransform_ = *tr;
							}
						}
					}
				}

				if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || (!gizmoDragging_ && ImGui::IsMouseDragging(ImGuiMouseButton_Left)))
				{
					const ImVec2 delta = ImGui::GetIO().MouseDelta;
					editorCamera_.setPosition(editorCamera_.position() + Vec2(-delta.x * fbScale.x, delta.y * fbScale.y) / editorCamera_.zoom());
				}
				else if (gizmoDragging_ && ImGui::IsMouseDown(ImGuiMouseButton_Left))
				{
					const Entity sel = session_.selectedEntity();
					if (sel.isValid() && session_.scene().registry().isAlive(sel))
					{
						if (auto *tr = session_.scene().registry().tryGet<Transform2DComponent>(sel))
						{
							const Vec2 wd = worldPos - gizmoDragStartWorld_;
							if (toolMode_ == ViewportToolMode::MOVE)
								tr->position = gizmoStartTransform_.position + wd;
							else if (toolMode_ == ViewportToolMode::ROTATE)
								tr->rotationDeg = gizmoStartTransform_.rotationDeg + wd.x * 0.5f;
							else if (toolMode_ == ViewportToolMode::SCALE)
							{
								tr->scale.x = std::clamp(gizmoStartTransform_.scale.x + wd.x * 0.01f, 0.05f, 20.0f);
								tr->scale.y = std::clamp(gizmoStartTransform_.scale.y + wd.y * 0.01f, 0.05f, 20.0f);
							}
							else // SHEAR
							{
								tr->scale.x = std::clamp(gizmoStartTransform_.scale.x + wd.x * 0.008f, 0.1f, 20.0f);
								tr->rotationDeg = gizmoStartTransform_.rotationDeg - wd.x * 0.15f;
							}
							session_.scene().updateWorldTransforms();
						}
					}
				}

				if (gizmoDragging_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
				{
					gizmoDragging_ = false;
					const Entity sel = session_.selectedEntity();
					if (sel.isValid() && session_.scene().registry().isAlive(sel))
					{
						if (auto *tr = session_.scene().registry().tryGet<Transform2DComponent>(sel))
						{
							const Transform2DComponent targetTr = *tr;
							*tr = gizmoStartTransform_;
							session_.setComponent(sel, "Transform2D", nlohmann::json{
							                                              { "position",    { targetTr.position.x, targetTr.position.y } },
                                                                          { "rotationDeg", targetTr.rotationDeg                         },
                                                                          { "scale",       { targetTr.scale.x, targetTr.scale.y }       }
                            });
						}
					}
				}

				// Right-click selection with same-spot overlap cycling + context menu
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
				{
					const auto hits = collectWorldEntitiesAt(worldPos);
					if (!hits.empty())
					{
						const float dx = mp.x - rightClickLastScreen_.x;
						const float dy = mp.y - rightClickLastScreen_.y;
						const bool sameSpot = (dx * dx + dy * dy) <= (36.0f * appliedUiScale_ * appliedUiScale_);
						if (sameSpot && rightClickCandidates_.size() == hits.size())
							rightClickCycleIdx_ = (rightClickCycleIdx_ + 1) % hits.size();
						else
							rightClickCycleIdx_ = 0;

						rightClickLastScreen_ = Vec2(mp.x, mp.y);
						rightClickCandidates_ = hits;
						session_.setSelectedEntity(hits[rightClickCycleIdx_]);
						openViewportEntityCtx_ = true;
					}
					else
					{
						rightClickCandidates_.clear();
						rightClickCycleIdx_ = 0;
						ImGui::OpenPopup("ViewportBlankCtx");
					}
				}
			}

			if (openViewportEntityCtx_)
			{
				ImGui::OpenPopup("ViewportEntityCtx");
				openViewportEntityCtx_ = false;
			}
			if (ImGui::BeginPopup("ViewportEntityCtx"))
			{
				if (rightClickCandidates_.size() > 1)
				{
					if (ImGui::BeginMenu(loc.format("ctx.cycle_overlapping", std::to_string(rightClickCandidates_.size())).c_str()))
					{
						for (size_t i = 0; i < rightClickCandidates_.size(); ++i)
						{
							const Entity cand = rightClickCandidates_[i];
							if (!session_.scene().registry().isAlive(cand))
								continue;
							const auto *ctag = session_.scene().registry().tryGet<TagComponent>(cand);
							const std::string cname = ctag ? ctag->name : ("Entity #" + std::to_string(cand.raw()));
							if (ImGui::MenuItem((cname + "##Cand_" + std::to_string(i)).c_str(), nullptr, session_.selectedEntity() == cand))
							{
								rightClickCycleIdx_ = i;
								session_.setSelectedEntity(cand);
							}
						}
						ImGui::EndMenu();
					}
					ImGui::Separator();
				}
				renderEntityContextMenuItems("viewport.entity", session_.selectedEntity());
				ImGui::EndPopup();
			}
			if (ImGui::BeginPopup("ViewportBlankCtx"))
			{
				bool g = settings_.data().showViewportGrid;
				if (ImGui::MenuItem(loc.get("settings.show_grid").c_str(), nullptr, &g))
				{
					settings_.data().showViewportGrid = g;
					settings_.save();
				}
				ImGui::Separator();
				if (ImGui::MenuItem(loc.get("ctx.close_panel").c_str()))
				{
					moduleRegistry_.setVisible("viewport", false);
					saveModuleVisibilitySettings();
				}
				ImGui::EndPopup();
			}
		}

		// Dedicated Bottom Toolbar: Left [Reset Camera] BEFORE Colliders/Lights/Occluders | Center [Tool Modes] | Right [Zoom + Quads/DC]
		ImGui::Separator();
		const float winX = ImGui::GetWindowPos().x;
		const float rowRightEdge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		const auto &st = pipeline_.renderer().lastStats();
		char zoomBuf[48] = {};
		std::snprintf(zoomBuf, sizeof(zoomBuf), loc.get("viewport.zoom_100").c_str(), editorCamera_.zoom() * 100.0f);
		char statsBuf[96] = {};
		std::snprintf(statsBuf, sizeof(statsBuf), loc.get("viewport.stats_short").c_str(), st.drawCalls, st.emittedQuads, st.culledSprites);
		const float zoomBtnW = ImGui::CalcTextSize(zoomBuf).x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f;
		const float statsW = ImGui::CalcTextSize(statsBuf).x + 6.0f * appliedUiScale_;

		if (ImGui::SmallButton(loc.get("viewport.reset_camera").c_str()))
		{
			editorCamera_.setPosition(Vec2(0.0f));
			editorCamera_.setZoom(1.0f);
		}
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.colliders").c_str(), &session_.debugDrawFlags().colliders);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.lights").c_str(), &session_.debugDrawFlags().lights);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.occluders").c_str(), &session_.debugDrawFlags().occluders);

		if (twoRowToolbar)
		{
			const float lastEndX = ImGui::GetItemRectMax().x - winX;
			if (rowRightEdge - zoomBtnW > lastEndX + ImGui::GetStyle().ItemSpacing.x)
			{
				ImGui::SameLine(rowRightEdge - zoomBtnW);
				if (ImGui::SmallButton(zoomBuf))
					editorCamera_.setZoom(1.0f);
			}
		}
		else
		{
			ImGui::SameLine();
			ImGui::TextDisabled("|");
		}

		struct ToolEntry
		{
			ViewportToolMode mode;
			const char *key;
		};
		static constexpr ToolEntry kTools[] = {
			{ ViewportToolMode::MOVE,   "tool.move"   },
			{ ViewportToolMode::ROTATE, "tool.rotate" },
			{ ViewportToolMode::SCALE,  "tool.scale"  },
			{ ViewportToolMode::SHEAR,  "tool.shear"  }
		};
		for (size_t ti = 0; ti < 4; ++ti)
		{
			if (!twoRowToolbar || ti > 0)
				ImGui::SameLine();
			const bool active = (toolMode_ == kTools[ti].mode);
			if (active)
				pushAccentButtonStyle(accentColor_);
			if (ImGui::SmallButton(loc.get(kTools[ti].key).c_str()))
				toolMode_ = kTools[ti].mode;
			if (active)
				popAccentButtonStyle();
		}

		const float lastToolEndX = ImGui::GetItemRectMax().x - winX;
		const float rightNeeded = twoRowToolbar ? statsW : (zoomBtnW + statsW + ImGui::GetStyle().ItemSpacing.x);
		if (rowRightEdge - rightNeeded > lastToolEndX + ImGui::GetStyle().ItemSpacing.x)
		{
			ImGui::SameLine(rowRightEdge - rightNeeded);
			if (!twoRowToolbar)
			{
				if (ImGui::SmallButton(zoomBuf))
					editorCamera_.setZoom(1.0f);
				ImGui::SameLine();
			}
			ImGui::TextDisabled("%s", statsBuf);
		}
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("viewport", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawHierarchyPanel()
{
	if (!moduleRegistry_.isVisible("hierarchy"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.hierarchy") + "###Hierarchy";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();
		drawPanelBlankContextMenu("hierarchy", [&]() {
			if (ImGui::MenuItem(loc.get("hierarchy.add_sprite").c_str()))
			{
				const Entity e = session_.createEntity("Sprite");
				session_.setComponent(e, "Sprite", nlohmann::json{
				                                       { "size", { 64.0f, 64.0f }            },
                                                       { "tint", { 0.4f, 0.75f, 1.0f, 1.0f } }
                });
				session_.setSelectedEntity(e);
			}
		});

		if (ImGui::Button(loc.get("hierarchy.add_sprite").c_str()))
		{
			const Entity e = session_.createEntity("Sprite");
			session_.setComponent(e, "Sprite", nlohmann::json{
			                                       { "size", { 64.0f, 64.0f }            },
                                                   { "tint", { 0.4f, 0.75f, 1.0f, 1.0f } }
            });
			session_.setSelectedEntity(e);
		}
		ImGui::SameLine();
		if (ImGui::Button(loc.get("hierarchy.add_light").c_str()))
		{
			const Entity e = session_.createEntity("PointLight");
			session_.setComponent(e, "Light2D", nlohmann::json{
			                                        { "type",      0      },
                                                    { "radius",    260.0f },
                                                    { "intensity", 1.5f   }
            });
			session_.setSelectedEntity(e);
		}
		ImGui::SameLine();
		const bool hasSel = session_.selectedEntity().isValid() && session_.scene().registry().isAlive(session_.selectedEntity());
		ImGui::BeginDisabled(!hasSel);
		if (ImGui::Button(loc.get("entity.delete").c_str()))
			openDeleteEntityModal(session_.selectedEntity());
		ImGui::EndDisabled();

		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##HierSearch", loc.get("hierarchy.search").c_str(), hierarchySearchBuf_, sizeof(hierarchySearchBuf_));
		ImGui::Separator();

		// Scene root row (supports Rename Scene modal)
		ImGui::AlignTextToFramePadding();
		ImGui::Text("[%s] %s", loc.get("menu.scene").c_str(), session_.scene().name().c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(loc.get("action.rename").c_str()))
		{
			copyToBuffer(renameSceneNameBuf_, sizeof(renameSceneNameBuf_), session_.scene().name());
			renameSceneError_.clear();
			showRenameSceneModal_ = true;
			openRenameScenePopup_ = true;
		}
		const auto &ents = session_.scene().registry().aliveEntities();
		ImGui::TextDisabled(loc.get("hierarchy.entities").c_str(), ents.size());

		ImGui::BeginChild("HierarchyScroll");
		if (ImGui::IsWindowFocused() && hasSel && ImGui::IsKeyPressed(ImGuiKey_F2, false))
		{
			const auto *tag = session_.scene().registry().tryGet<TagComponent>(session_.selectedEntity());
			copyToBuffer(renameEntityBuf_, sizeof(renameEntityBuf_), tag ? tag->name : "");
			renameEntityTarget_ = session_.selectedEntity();
			openRenameEntityPopup_ = true;
		}
		const float eyeSz = ImGui::GetTextLineHeightWithSpacing();
		for (Entity e : ents)
		{
			const auto *tag = session_.scene().registry().tryGet<TagComponent>(e);
			const std::string name = tag ? tag->name : loc.get("common.entity");
			if (hierarchySearchBuf_[0] != '\0' && name.find(hierarchySearchBuf_) == std::string::npos)
				continue;

			const bool entActive = tag ? tag->active : true;
			ImGui::PushID(static_cast<int>(e.raw() & 0x7FFFFFFF));
			if (drawEyeIconButton("##EyeBtn", entActive, eyeSz, loc.get("hierarchy.eye_toggle").c_str()))
				session_.setEntityActive(e, !entActive);

			ImGui::SameLine();
			if (!entActive)
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			const std::string label = name + "##Ent_" + std::to_string(e.raw());
			if (ImGui::Selectable(label.c_str(), session_.selectedEntity() == e))
				session_.setSelectedEntity(e);
			if (!entActive)
				ImGui::PopStyleColor();

			if (ImGui::BeginPopupContextItem())
			{
				renderEntityContextMenuItems("hierarchy.entity", e);
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();

		if (openRenameEntityPopup_)
		{
			ImGui::OpenPopup("RenameEntityPopup");
			openRenameEntityPopup_ = false;
		}
		if (ImGui::BeginPopup("RenameEntityPopup"))
		{
			if (ImGui::InputText("##EntNewName", renameEntityBuf_, sizeof(renameEntityBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
			{
				if (renameEntityTarget_.isValid() && renameEntityBuf_[0] != '\0')
					session_.renameEntity(renameEntityTarget_, renameEntityBuf_);
				ImGui::CloseCurrentPopup();
			}
			if (ImGui::Button(loc.get("action.confirm").c_str()))
			{
				if (renameEntityTarget_.isValid() && renameEntityBuf_[0] != '\0')
					session_.renameEntity(renameEntityTarget_, renameEntityBuf_);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button(loc.get("action.cancel").c_str()))
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("hierarchy", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawInspectorPanel()
{
	if (!moduleRegistry_.isVisible("inspector"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.inspector") + "###Inspector";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();
		drawPanelBlankContextMenu("inspector");
		const Entity sel = session_.selectedEntity();
		if (!sel.isValid() || !session_.scene().registry().isAlive(sel))
		{
			ImGui::TextDisabled("%s", loc.get("inspector.select_entity").c_str());
		}
		else
		{
			auto &reg = session_.scene().registry();
			if (auto *tag = reg.tryGet<TagComponent>(sel))
			{
				char nameBuf[128] = {};
				std::snprintf(nameBuf, sizeof(nameBuf), "%s", tag->name.c_str());
				if (ImGui::InputText(loc.get("prop.name").c_str(), nameBuf, sizeof(nameBuf), ImGuiInputTextFlags_EnterReturnsTrue))
					session_.renameEntity(sel, nameBuf);
			}
			if (auto *tr = reg.tryGet<Transform2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.transform2d").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					Vec2 pos = tr->position;
					float rot = tr->rotationDeg;
					Vec2 scl = tr->scale;
					if (ImGui::DragFloat2(loc.get("prop.position").c_str(), &pos.x, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
					if (ImGui::DragFloat(loc.get("prop.rotation").c_str(), &rot, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
					if (ImGui::DragFloat2(loc.get("prop.scale").c_str(), &scl.x, 0.05f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
				}
			}
			if (auto *ph = reg.tryGet<PseudoHeightComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.pseudo_height").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					float z = ph->zOffset;
					if (ImGui::DragFloat(loc.get("prop.z_offset").c_str(), &z, 0.5f, 0.0f, 500.0f))
						session_.setComponent(sel, "PseudoHeight", nlohmann::json{
						                                               { "zOffset", z }
                        });
				}
			}
			if (auto *spr = reg.tryGet<SpriteComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.sprite").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					Color tint = spr->tint;
					Vec2 sz = spr->size;
					int layer = spr->layer;
					if (ImGui::ColorEdit4(loc.get("prop.tint").c_str(), &tint.r))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "tint", { tint.r, tint.g, tint.b, tint.a } }
                        });
					if (ImGui::DragFloat2(loc.get("prop.size").c_str(), &sz.x, 1.0f))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "size", { sz.x, sz.y } }
                        });
					if (ImGui::DragInt(loc.get("prop.layer").c_str(), &layer))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "layer", layer }
                        });
				}
			}
			if (auto *light = reg.tryGet<Light2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.light2d").c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					float intensity = light->intensity;
					float radius = light->radius;
					Color col = light->color;
					if (ImGui::ColorEdit4(loc.get("prop.color").c_str(), &col.r))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "color", { col.r, col.g, col.b, col.a } }
                        });
					if (ImGui::DragFloat(loc.get("prop.intensity").c_str(), &intensity, 0.05f, 0.0f, 10.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "intensity", intensity }
                        });
					if (ImGui::DragFloat(loc.get("prop.radius").c_str(), &radius, 2.0f, 8.0f, 2000.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "radius", radius }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.light2d")).c_str()))
						session_.removeComponent(sel, "Light2D");
				}
			}
			if (auto *txt = reg.tryGet<Text2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.text2d").c_str()))
				{
					char textBuf[256] = {};
					std::snprintf(textBuf, sizeof(textBuf), "%s", txt->text.c_str());
					if (ImGui::InputText(loc.get("prop.text").c_str(), textBuf, sizeof(textBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "text", textBuf }
                        });
					float fontSize = txt->fontSize;
					if (ImGui::DragFloat(loc.get("prop.font_size").c_str(), &fontSize, 0.5f, 6.0f, 256.0f))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "fontSize", fontSize }
                        });
					Color col = txt->color;
					if (ImGui::ColorEdit4(loc.get("prop.text_color").c_str(), &col.r))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "color", { col.r, col.g, col.b, col.a } }
                        });
					float outW = txt->outlineWidth;
					if (ImGui::DragFloat(loc.get("prop.outline_width").c_str(), &outW, 0.25f, 0.0f, 16.0f))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "outlineWidth", outW }
                        });
					bool vis = txt->visible;
					if (ImGui::Checkbox(loc.get("prop.text_visible").c_str(), &vis))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "visible", vis }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.text2d")).c_str()))
						session_.removeComponent(sel, "Text2D");
				}
			}
			if (auto *anim = reg.tryGet<AnimatorComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.animator").c_str()))
				{
					char clipBuf[128] = {};
					std::snprintf(clipBuf, sizeof(clipBuf), "%s", anim->currentClip.c_str());
					if (ImGui::InputText(loc.get("prop.clip").c_str(), clipBuf, sizeof(clipBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "currentClip", clipBuf }
                        });
					float spd = anim->speed;
					if (ImGui::DragFloat(loc.get("prop.speed").c_str(), &spd, 0.05f, 0.0f, 10.0f))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "speed", spd }
                        });
					bool play = anim->playing;
					if (ImGui::Checkbox(loc.get("prop.playing").c_str(), &play))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "playing", play }
                        });
					bool lp = anim->loop;
					if (ImGui::Checkbox(loc.get("prop.loop").c_str(), &lp))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "loop", lp }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.animator")).c_str()))
						session_.removeComponent(sel, "Animator");
				}
			}
			if (auto *cam = reg.tryGet<Camera2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.camera2d").c_str()))
				{
					float zoom = cam->zoom;
					if (ImGui::DragFloat(loc.get("prop.zoom").c_str(), &zoom, 0.05f, 0.05f, 20.0f))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "zoom", zoom }
                        });
					bool pri = cam->primary;
					if (ImGui::Checkbox(loc.get("prop.primary_camera").c_str(), &pri))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "primary", pri }
                        });
					bool pp = cam->pixelPerfect;
					if (ImGui::Checkbox(loc.get("prop.pixel_perfect").c_str(), &pp))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "pixelPerfect", pp }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.camera2d")).c_str()))
						session_.removeComponent(sel, "Camera2D");
				}
			}
			if (auto *rb = reg.tryGet<RigidBody2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.rigidbody2d").c_str()))
				{
					const std::string bodyTypeStatic = loc.get("body_type.static");
					const std::string bodyTypeKinematic = loc.get("body_type.kinematic");
					const std::string bodyTypeDynamic = loc.get("body_type.dynamic");
					const char *bodyTypes[] = { bodyTypeStatic.c_str(), bodyTypeKinematic.c_str(), bodyTypeDynamic.c_str() };
					int bt = static_cast<int>(rb->bodyType);
					if (ImGui::Combo(loc.get("prop.body_type").c_str(), &bt, bodyTypes, 3))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "bodyType", bt }
                        });
					bool fr = rb->fixedRotation;
					if (ImGui::Checkbox(loc.get("prop.fixed_rotation").c_str(), &fr))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "fixedRotation", fr }
                        });
					float damp = rb->linearDamping;
					if (ImGui::DragFloat(loc.get("prop.linear_damping").c_str(), &damp, 0.1f, 0.0f, 50.0f))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "linearDamping", damp }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.rigidbody2d")).c_str()))
						session_.removeComponent(sel, "RigidBody2D");
				}
			}
			if (auto *col = reg.tryGet<Collider2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.collider2d").c_str()))
				{
					const std::string shapeBox = loc.get("shape.box");
					const std::string shapeCircle = loc.get("shape.circle");
					const std::string shapePolygon = loc.get("shape.polygon");
					const char *shapes[] = { shapeBox.c_str(), shapeCircle.c_str(), shapePolygon.c_str() };
					int sh = static_cast<int>(col->shape);
					if (ImGui::Combo(loc.get("prop.shape").c_str(), &sh, shapes, 3))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "shape", sh }
                        });
					Vec2 he = col->halfExtents;
					if (ImGui::DragFloat2(loc.get("prop.half_extents").c_str(), &he.x, 1.0f, 1.0f, 2000.0f))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "halfExtents", { he.x, he.y } }
                        });
					float rad = col->radius;
					const std::string radiusLabel = loc.get("prop.radius") + "##Col";
					if (ImGui::DragFloat(radiusLabel.c_str(), &rad, 1.0f, 1.0f, 2000.0f))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "radius", rad }
                        });
					bool sens = col->isSensor;
					if (ImGui::Checkbox(loc.get("prop.is_sensor").c_str(), &sens))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "isSensor", sens }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.collider2d")).c_str()))
						session_.removeComponent(sel, "Collider2D");
				}
			}
			if (auto *em = reg.tryGet<ParticleEmitterComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.particle_emitter").c_str()))
				{
					float rate = em->rate;
					if (ImGui::DragFloat(loc.get("prop.emission_rate").c_str(), &rate, 1.0f, 0.0f, 500.0f))
						session_.setComponent(sel, "ParticleEmitter", nlohmann::json{
						                                                  { "rate", rate }
                        });
					bool play = em->playing;
					if (ImGui::Checkbox(loc.get("prop.emitter_playing").c_str(), &play))
						session_.setComponent(sel, "ParticleEmitter", nlohmann::json{
						                                                  { "playing", play }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.particle_emitter")).c_str()))
						session_.removeComponent(sel, "ParticleEmitter");
				}
			}
			if (auto *aud = reg.tryGet<AudioSource2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.audio_source2d").c_str()))
				{
					char pathBuf[256] = {};
					std::snprintf(pathBuf, sizeof(pathBuf), "%s", aud->audio.pathHint.c_str());
					if (ImGui::InputText(loc.get("prop.audio_path").c_str(), pathBuf, sizeof(pathBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "audio", { { "pathHint", pathBuf } } }
                        });
					float vol = aud->volume;
					if (ImGui::DragFloat(loc.get("prop.volume").c_str(), &vol, 0.02f, 0.0f, 2.0f))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "volume", vol }
                        });
					bool pos = aud->playOnStart;
					if (ImGui::Checkbox(loc.get("prop.play_on_start").c_str(), &pos))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "playOnStart", pos }
                        });
					bool sp = aud->spatial2D;
					if (ImGui::Checkbox(loc.get("prop.spatial_2d").c_str(), &sp))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "spatial2D", sp }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.audio_source2d")).c_str()))
						session_.removeComponent(sel, "AudioSource2D");
				}
			}
			if (auto *sc = reg.tryGet<ScriptComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.script").c_str()))
				{
					char pathBuf[256] = {};
					std::snprintf(pathBuf, sizeof(pathBuf), "%s", sc->script.pathHint.c_str());
					if (ImGui::InputText(loc.get("prop.script_path").c_str(), pathBuf, sizeof(pathBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Script", nlohmann::json{
						                                         { "script", { { "pathHint", pathBuf } } }
                        });
					bool en = sc->enabled;
					if (ImGui::Checkbox(loc.get("prop.script_enabled").c_str(), &en))
						session_.setComponent(sel, "Script", nlohmann::json{
						                                         { "enabled", en }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.script")).c_str()))
						session_.removeComponent(sel, "Script");
				}
			}
			if (auto *uie = reg.tryGet<UIElementComponent>(sel))
			{
				if (ImGui::CollapsingHeader(loc.get("comp.ui_element").c_str()))
				{
					char textBuf[256] = {};
					std::snprintf(textBuf, sizeof(textBuf), "%s", uie->text.c_str());
					if (ImGui::InputText(loc.get("prop.ui_text").c_str(), textBuf, sizeof(textBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "text", textBuf }
                        });
					float prog = uie->progress;
					if (ImGui::SliderFloat(loc.get("prop.progress").c_str(), &prog, 0.0f, 1.0f))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "progress", prog }
                        });
					bool vis = uie->visible;
					if (ImGui::Checkbox(loc.get("prop.ui_visible").c_str(), &vis))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "visible", vis }
                        });
					if (ImGui::SmallButton(loc.format("component.remove_type", loc.get("comp.ui_element")).c_str()))
						session_.removeComponent(sel, "UIElement");
				}
			}

			ImGui::Separator();
			if (ImGui::Button(loc.get("component.add").c_str(), ImVec2(-1.0f, 0.0f)))
				ImGui::OpenPopup("AddComponentPopup");
			if (ImGui::BeginPopup("AddComponentPopup"))
			{
				struct ComponentMenuEntry
				{
					const char *typeName;
					const char *labelKey;
				};
				static const ComponentMenuEntry kComponentMenu[] = {
					{ "Sprite",           "comp.sprite"            },
					{ "Animator",         "comp.animator"          },
					{ "Text2D",           "comp.text2d"            },
					{ "PseudoHeight",     "comp.pseudo_height"     },
					{ "Light2D",          "comp.light2d"           },
					{ "ShadowCaster2D",   "comp.shadow_caster2d"   },
					{ "ShadowOccluder2D", "comp.shadow_occluder2d" },
					{ "Camera2D",         "comp.camera2d"          },
					{ "Tilemap",          "comp.tilemap"           },
					{ "Parallax",         "comp.parallax"          },
					{ "ParticleEmitter",  "comp.particle_emitter"  },
					{ "RigidBody2D",      "comp.rigidbody2d"       },
					{ "Collider2D",       "comp.collider2d"        },
					{ "Script",           "comp.script"            },
					{ "AudioSource2D",    "comp.audio_source2d"    },
					{ "AudioListener2D",  "comp.audio_listener2d"  },
					{ "UICanvas",         "comp.ui_canvas"         },
					{ "UIElement",        "comp.ui_element"        }
				};
				for (const ComponentMenuEntry &entry : kComponentMenu)
				{
					if (ImGui::MenuItem(loc.get(entry.labelKey).c_str()))
						session_.setComponent(sel, entry.typeName, nlohmann::json::object());
				}
				ImGui::EndPopup();
			}
		}
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("inspector", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawAssetBrowserPanel()
{
	if (!moduleRegistry_.isVisible("assets"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.assets") + "###Assets";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();
		drawPanelBlankContextMenu("assets", [&]() {
			if (ImGui::MenuItem(loc.get("asset.import").c_str()))
				promptImportAssetDialog();
			if (ImGui::MenuItem(loc.get("asset.rescan").c_str(), nullptr, false, session_.hasProject()))
				session_.scanAssets();
		});

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("asset.import").c_str()))
			promptImportAssetDialog();
		popAccentButtonStyle();

		ImGui::SameLine();
		ImGui::BeginDisabled(!session_.hasProject());
		if (ImGui::Button(loc.get("asset.rescan").c_str()))
			session_.scanAssets();
		ImGui::EndDisabled();

		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##AssetFilter", loc.get("asset.filter").c_str(), assetSearchBuf_, sizeof(assetSearchBuf_));

		if (!assetFeedbackMsg_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, assetFeedbackIsError_ ? toImVec4(dangerColor_) : toImVec4(successColor_));
			ImGui::TextWrapped("%s", assetFeedbackMsg_.c_str());
			ImGui::PopStyleColor();
		}
		else if (!session_.hasProject())
		{
			ImGui::TextDisabled("%s", loc.get("asset.no_project").c_str());
		}

		ImGui::Separator();
		ImGui::BeginChild("AssetScroll");

		if (ImGui::IsWindowFocused() && !selectedAssetPath_.empty() && ImGui::IsKeyPressed(ImGuiKey_F2, false))
		{
			renameAssetOldPath_ = selectedAssetPath_;
			copyToBuffer(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(selectedAssetPath_).filename()));
			renameAssetError_.clear();
			showRenameAssetModal_ = true;
			openRenameAssetPopup_ = true;
		}

		for (const auto &rec : session_.assetDb().allRecords())
		{
			if (assetSearchBuf_[0] != '\0' && rec.virtualPath.find(assetSearchBuf_) == std::string::npos)
				continue;
			const std::string typeKey = std::string("asset.type.") + AssetMeta::typeToString(rec.type);
			const std::string rowLabel = "[" + loc.get(typeKey) + "] " + rec.virtualPath + "##Asset_" + rec.virtualPath;
			const bool isSelected = (selectedAssetPath_ == rec.virtualPath);
			if (ImGui::Selectable(rowLabel.c_str(), isSelected, ImGuiSelectableFlags_AllowDoubleClick))
			{
				selectedAssetPath_ = rec.virtualPath;
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					if (rec.type == AssetType::SCENE)
						requestGuardedAction(PendingAction::OPEN_SCENE_PATH, rec.virtualPath);
					else if (rec.type == AssetType::AUDIO)
					{
						if (session_.audio().playSfx(rec.virtualPath, AudioBus::UI) == 0)
						{
							assetFeedbackMsg_ = loc.get("audio.preview_missing") + rec.virtualPath;
							assetFeedbackIsError_ = true;
						}
						else
						{
							audioPreviewPath_ = rec.virtualPath;
							assetFeedbackMsg_.clear();
						}
					}
				}
			}
			if (ImGui::BeginPopupContextItem())
			{
				selectedAssetPath_ = rec.virtualPath;
				if (rec.type == AssetType::SCENE && ImGui::MenuItem(loc.get("asset.open_scene").c_str()))
					requestGuardedAction(PendingAction::OPEN_SCENE_PATH, rec.virtualPath);
				if (rec.type == AssetType::AUDIO)
				{
					if (ImGui::MenuItem(loc.get("audio.play_preview").c_str()))
					{
						if (session_.audio().playSfx(rec.virtualPath, AudioBus::UI) == 0)
						{
							assetFeedbackMsg_ = loc.get("audio.preview_missing") + rec.virtualPath;
							assetFeedbackIsError_ = true;
						}
						else
						{
							audioPreviewPath_ = rec.virtualPath;
							assetFeedbackMsg_.clear();
						}
					}
					if (ImGui::MenuItem(loc.get("audio.stop_all").c_str()))
						session_.audio().stopAll();
				}
				if (ImGui::MenuItem(loc.get("asset.rename").c_str()))
				{
					renameAssetOldPath_ = rec.virtualPath;
					copyToBuffer(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(rec.virtualPath).filename()));
					renameAssetError_.clear();
					showRenameAssetModal_ = true;
					openRenameAssetPopup_ = true;
				}
				ImGui::EndPopup();
			}
		}
		ImGui::EndChild();
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("assets", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawConsolePanel()
{
	if (!moduleRegistry_.isVisible("console"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.console") + "###Console";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();
		drawPanelBlankContextMenu("console", [&]() {
			ImGui::MenuItem(loc.get("console.auto_scroll").c_str(), nullptr, &autoScrollConsole_);
		});
		const std::string levelTrace = loc.get("loglevel.trace");
		const std::string levelDebug = loc.get("loglevel.debug");
		const std::string levelInfo = loc.get("loglevel.info");
		const std::string levelWarn = loc.get("loglevel.warn");
		const std::string levelError = loc.get("loglevel.error");
		const char *levels[] = { levelTrace.c_str(), levelDebug.c_str(), levelInfo.c_str(), levelWarn.c_str(), levelError.c_str() };
		ImGui::SetNextItemWidth(90.0f * appliedUiScale_);
		ImGui::Combo(loc.get("console.level").c_str(), &logFilterLevel_, levels, 5);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f * appliedUiScale_);
		ImGui::InputText(loc.get("console.module").c_str(), logModuleFilter_, sizeof(logModuleFilter_));
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("console.auto_scroll").c_str(), &autoScrollConsole_);

		ImGui::Separator();
		ImGui::BeginChild("LogScroll", ImVec2(0, -32 * appliedUiScale_), false);
		const bool isLight = (settings_.data().theme == EditorTheme::LIGHT_STUDIO);
		for (const LogEntry &entry : Log::instance().recentEntries())
		{
			if (static_cast<int>(entry.level) < logFilterLevel_)
				continue;
			if (logModuleFilter_[0] != '\0' && entry.module.find(logModuleFilter_) == std::string::npos)
				continue;

			ImVec4 col = isLight ? ImVec4(0.14f, 0.16f, 0.22f, 1.0f) : ImVec4(0.84f, 0.87f, 0.92f, 1.0f);
			if (entry.level == LogLevel::WARN)
				col = isLight ? ImVec4(0.72f, 0.45f, 0.05f, 1.0f) : ImVec4(0.95f, 0.78f, 0.30f, 1.0f);
			else if (entry.level == LogLevel::ERR || entry.level == LogLevel::FATAL)
				col = isLight ? ImVec4(0.76f, 0.14f, 0.16f, 1.0f) : ImVec4(0.96f, 0.36f, 0.36f, 1.0f);
			else if (entry.level <= LogLevel::DEBUG)
				col = isLight ? ImVec4(0.42f, 0.46f, 0.54f, 1.0f) : ImVec4(0.56f, 0.60f, 0.68f, 1.0f);

			ImGui::PushStyleColor(ImGuiCol_Text, col);
			ImGui::TextUnformatted(("[" + std::string(Log::levelToString(entry.level)) + "][" + entry.module + "] " + entry.message).c_str());
			ImGui::PopStyleColor();
		}
		if (autoScrollConsole_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
			ImGui::SetScrollHereY(1.0f);
		ImGui::EndChild();

		if (ImGui::InputText(loc.get("console.lua_repl").c_str(), luaReplBuf_, sizeof(luaReplBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
		{
			std::string err;
			if (!EditorLuaRunner::executeString(session_, luaReplBuf_, "repl.lua", err))
				VERYA_LOG_ERROR("REPL", err);
			luaReplBuf_[0] = '\0';
		}
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("console", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawProfilerPanel()
{
	if (!moduleRegistry_.isVisible("profiler"))
		return;

	auto &loc = Localization::instance();
	bool visible = true;
	const std::string title = loc.get("panel.profiler") + "###Profiler";
	if (ImGui::Begin(title.c_str(), &visible))
	{
		enableFullTitleBarDockDrag();
		drawPanelBlankContextMenu("profiler");
		const float fps = clock_.fps();
		const float ms = (fps > 0.001f) ? (1000.0f / fps) : 0.0f;
		ImGui::Text(loc.get("profiler.fps").c_str(), fps, ms);
		ImGui::TextDisabled(loc.get("profiler.gpu").c_str(), rhi_.gpuName().c_str());
		ImGui::Separator();

		const auto &st = pipeline_.renderer().lastStats();
		ImGui::Text(loc.get("profiler.submitted").c_str(), st.submittedSprites);
		ImGui::Text(loc.get("profiler.culled").c_str(), st.culledSprites);
		ImGui::Text(loc.get("profiler.quads").c_str(), st.emittedQuads);
		ImGui::Text(loc.get("profiler.draw_calls").c_str(), st.drawCalls);
		ImGui::Text(loc.get("profiler.entities").c_str(), session_.scene().registry().aliveCount());
		ImGui::Separator();

		ImGui::PlotLines(
		    "##FrameTime",
		    frameTimeHistory_.data(),
		    static_cast<int>(frameTimeHistory_.size()),
		    static_cast<int>(frameHistoryIdx_),
		    loc.get("profiler.frame_ms").c_str(),
		    0.0f,
		    33.3f,
		    ImVec2(-1.0f, 64.0f * appliedUiScale_));
	}
	ImGui::End();

	if (!visible)
	{
		moduleRegistry_.setVisible("profiler", false);
		saveModuleVisibilitySettings();
	}
}

void EditorApp::drawNewProjectModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("action.new_project") + "###NewProjectPopup";
	if (openNewProjectPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openNewProjectPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 540.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showNewProjectModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showNewProjectModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showNewProjectModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextUnformatted(loc.get("launcher.project_name").c_str());
		ImGui::SetNextItemWidth(-1.0f);
		bool enterPressed = ImGui::InputText("##NewProjName", newProjNameBuf_, sizeof(newProjNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);

		ImGui::TextUnformatted(loc.get("launcher.project_location").c_str());
		const float browseW = ImGui::CalcTextSize(loc.get("action.browse").c_str()).x + 24.0f * appliedUiScale_;
		ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x));
		if (ImGui::InputText("##NewProjLocation", newProjDirBuf_, sizeof(newProjDirBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
			enterPressed = true;
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.browse").c_str(), ImVec2(browseW, 0.0f)))
			pendingDialog_ = DeferredDialogRequest::BROWSE_NEW_PROJECT_DIR;

		const std::string fullProjPath = (newProjDirBuf_[0] != '\0' && newProjNameBuf_[0] != '\0')
		    ? Paths::toUtf8((Paths::fromUtf8(newProjDirBuf_) / Paths::fromUtf8(newProjNameBuf_)).lexically_normal())
		    : std::string("");

		ImGui::Spacing();
		ImGui::TextDisabled("%s:", loc.get("launcher.full_path").c_str());
		ImGui::TextWrapped("%s", fullProjPath.empty() ? "-" : fullProjPath.c_str());

		if (!newProjError_.empty())
		{
			ImGui::Spacing();
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", newProjError_.c_str());
			ImGui::PopStyleColor();
		}

		ImGui::Separator();
		pushAccentButtonStyle(accentColor_);
		const bool createClicked = ImGui::Button(loc.get("action.create").c_str()) || enterPressed;
		popAccentButtonStyle();
		if (createClicked)
		{
			if (newProjNameBuf_[0] == '\0' || newProjDirBuf_[0] == '\0')
			{
				newProjError_ = loc.get("launcher.err_empty_name");
			}
			else if (EditorSettings::isProjectValid(fullProjPath))
			{
				newProjError_ = loc.get("launcher.err_exists");
			}
			else if (session_.createProject(fullProjPath, newProjNameBuf_))
			{
				settings_.recordRecentProject(session_.projectName(), session_.projectDir());
				settings_.save();
				copyToBuffer(exportNameBuf_, sizeof(exportNameBuf_), session_.projectName());
				syncExportBufferFromSettings();
				mode_ = EditorMode::WORKSPACE;
				hasPersistedDirtyState_ = false;
				showNewProjectModal_ = false;
				updateWindowTitle();
				ImGui::CloseCurrentPopup();
			}
			else
			{
				newProjError_ = loc.get("launcher.err_create_failed");
			}
		}
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showNewProjectModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawSettingsModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("settings.title") + "###SettingsCenterModal";
	if (openSettingsPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openSettingsPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float w = std::min(vp->WorkSize.x * 0.88f, 780.0f * appliedUiScale_);
	const float h = std::min(vp->WorkSize.y * 0.86f, 540.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Appearing);

	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showSettingsModal_, ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showSettingsModal_ || (capturingShortcutId_.empty() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
		{
			showSettingsModal_ = false;
			confirmClearRecent_ = false;
			capturingShortcutId_.clear();
			shortcutErrorMsg_.clear();
			ImGui::CloseCurrentPopup();
		}

		const float bodyH = std::max(140.0f, ImGui::GetContentRegionAvail().y - 44.0f * appliedUiScale_);
		const float navW = 160.0f * appliedUiScale_;

		if (ImGui::BeginChild("SettingsNav", ImVec2(navW, bodyH), true))
		{
			const char *tabKeys[] = {
				"settings.tab.general",
				"settings.tab.appearance",
				"settings.tab.paths",
				"settings.tab.projects",
				"settings.tab.modules",
				"settings.tab.shortcuts"
			};
			for (int i = 0; i < 6; ++i)
			{
				if (ImGui::Selectable(loc.get(tabKeys[i]).c_str(), settingsCategory_ == i))
				{
					settingsCategory_ = i;
					confirmClearRecent_ = false;
					capturingShortcutId_.clear();
					shortcutErrorMsg_.clear();
				}
			}
		}
		ImGui::EndChild();

		ImGui::SameLine();

		if (ImGui::BeginChild("SettingsContent", ImVec2(0.0f, bodyH), true))
		{
			if (settingsCategory_ == 0) // General
			{
				ImGui::TextUnformatted(loc.get("settings.tab.general").c_str());
				ImGui::Separator();
				ImGui::Spacing();

				ImGui::TextUnformatted(loc.get("settings.language").c_str());
				int langIdx = (loc.language() == Language::ZH_CN) ? 1 : 0;
				if (ImGui::RadioButton("English", &langIdx, 0))
				{
					loc.setLanguage(Language::EN);
					settings_.data().language = "en";
					settings_.save();
					updateWindowTitle();
				}
				ImGui::SameLine();
				if (ImGui::RadioButton("简体中文", &langIdx, 1))
				{
					loc.setLanguage(Language::ZH_CN);
					settings_.data().language = "zh-CN";
					settings_.save();
					updateWindowTitle();
				}

				ImGui::Spacing();
				ImGui::Separator();
				ImGui::Spacing();

				bool followDpi = settings_.data().followSystemDpi;
				if (ImGui::Checkbox(loc.get("settings.follow_dpi").c_str(), &followDpi))
				{
					settings_.data().followSystemDpi = followDpi;
					applyUiScale();
					settings_.save();
				}

				float uiScale = settings_.data().uiScale;
				if (ImGui::SliderFloat(loc.get("settings.ui_scale").c_str(), &uiScale, 0.75f, 2.50f, "%.2fx"))
				{
					settings_.data().uiScale = uiScale;
					applyUiScale();
					settings_.save();
				}

				const float presets[] = { 1.0f, 1.25f, 1.5f, 2.0f };
				for (size_t i = 0; i < 4; ++i)
				{
					if (i > 0)
						ImGui::SameLine();
					const std::string pLabel = std::to_string(static_cast<int>(presets[i] * 100.0f + 0.5f)) + "%";
					if (ImGui::SmallButton(pLabel.c_str()))
					{
						settings_.data().uiScale = presets[i];
						applyUiScale();
						settings_.save();
					}
				}
				ImGui::TextDisabled(loc.get("settings.effective_scale").c_str(), appliedUiScale_ * 100.0f);

				ImGui::Spacing();
				ImGui::Separator();
				ImGui::Spacing();
				// Bug A Fix: Separate Reset Default Settings vs Reset Default Layout (idempotent)
				if (ImGui::Button(loc.get("settings.reset_settings").c_str()))
				{
					settings_.resetPreferences();
					moduleRegistry_.resetDefaults();
					shortcutRegistry_.resetDefaults();
					loc.setLanguageByCode(settings_.data().language);
					buildBaseThemeStyle();
					applyUiScale();
					copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
					copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
					syncExportBufferFromSettings();
					settings_.save();
					updateWindowTitle();
				}
				ImGui::SameLine();
				if (ImGui::Button(loc.get("settings.reset_layout").c_str()))
				{
					moduleRegistry_.resetDefaults();
					saveModuleVisibilitySettings();
					resetDockRequested_ = true;
				}
				ImGui::TextDisabled("%s", loc.get("settings.reset_layout_hint").c_str());
			}
			else if (settingsCategory_ == 1) // Appearance
			{
				ImGui::TextUnformatted(loc.get("settings.tab.appearance").c_str());
				ImGui::Separator();
				ImGui::Spacing();

				const std::string tDark = loc.get("settings.theme.dark_slate");
				const std::string tLight = loc.get("settings.theme.light_studio");
				const std::string tMidnight = loc.get("settings.theme.midnight_blue");
				const char *themes[] = { tDark.c_str(), tLight.c_str(), tMidnight.c_str() };
				int themeIdx = static_cast<int>(settings_.data().theme);
				if (ImGui::Combo(loc.get("settings.theme").c_str(), &themeIdx, themes, 3))
				{
					settings_.data().theme = static_cast<EditorTheme>(std::clamp(themeIdx, 0, 2));
					buildBaseThemeStyle();
					applyUiScale();
					settings_.save();
				}

				ImGui::Spacing();
				bool grid = settings_.data().showViewportGrid;
				if (ImGui::Checkbox(loc.get("settings.show_grid").c_str(), &grid))
				{
					settings_.data().showViewportGrid = grid;
					settings_.save();
				}
			}
			else if (settingsCategory_ == 2) // Paths
			{
				ImGui::TextUnformatted(loc.get("settings.tab.paths").c_str());
				ImGui::Separator();
				ImGui::Spacing();

				const float browseW = ImGui::CalcTextSize(loc.get("action.browse").c_str()).x + 24.0f * appliedUiScale_;

				ImGui::TextUnformatted(loc.get("settings.default_project_dir").c_str());
				ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x));
				if (ImGui::InputText("##DefProjDir", settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
				{
					settings_.data().defaultProjectDir = settingsDefaultProjBuf_;
					settings_.save();
				}
				ImGui::SameLine();
				if (ImGui::Button((loc.get("action.browse") + "##ProjDir").c_str(), ImVec2(browseW, 0.0f)))
					pendingDialog_ = DeferredDialogRequest::BROWSE_SETTINGS_PROJECT_DIR;

				ImGui::Spacing();
				ImGui::TextUnformatted(loc.get("settings.default_export_dir").c_str());
				ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x));
				if (ImGui::InputText("##DefExportDir", settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
				{
					settings_.data().defaultExportDir = settingsDefaultExportBuf_;
					syncExportBufferFromSettings();
					settings_.save();
				}
				ImGui::SameLine();
				if (ImGui::Button((loc.get("action.browse") + "##ExportDir").c_str(), ImVec2(browseW, 0.0f)))
					pendingDialog_ = DeferredDialogRequest::BROWSE_SETTINGS_EXPORT_DIR;
			}
			else if (settingsCategory_ == 3) // Projects
			{
				ImGui::TextUnformatted(loc.get("settings.recent_section").c_str());
				ImGui::Separator();
				ImGui::Spacing();

				ImGui::TextDisabled(loc.get("settings.recent_count").c_str(), settings_.data().recentProjects.size());
				if (ImGui::Button(loc.get("launcher.clean_missing").c_str()))
				{
					settings_.pruneInvalidRecentProjects();
					settings_.save();
				}
				ImGui::SameLine();
				if (!confirmClearRecent_)
				{
					ImGui::PushStyleColor(ImGuiCol_ButtonHovered, toImVec4(dangerColor_));
					if (ImGui::Button(loc.get("launcher.clear_all").c_str()))
						confirmClearRecent_ = true;
					ImGui::PopStyleColor();
				}
				else
				{
					pushAccentButtonStyle(dangerColor_);
					if (ImGui::Button(loc.get("settings.confirm_clear_recent").c_str()))
					{
						settings_.clearRecentProjects();
						settings_.save();
						confirmClearRecent_ = false;
					}
					popAccentButtonStyle();
					ImGui::SameLine();
					if (ImGui::Button(loc.get("action.cancel").c_str()))
						confirmClearRecent_ = false;
				}

				ImGui::Separator();
				ImGui::BeginChild("SettingsRecentScroll", ImVec2(0.0f, 0.0f), false);
				std::string removePath;
				std::string delName;
				std::string delPath;
				for (size_t i = 0; i < settings_.data().recentProjects.size(); ++i)
				{
					const RecentProjectEntry &e = settings_.data().recentProjects[i];
					const bool valid = EditorSettings::isProjectValid(e.path);
					ImGui::PushID(static_cast<int>(i));
					ImGui::TextUnformatted(e.name.c_str());
					ImGui::SameLine();
					ImGui::PushStyleColor(ImGuiCol_Text, valid ? toImVec4(successColor_) : toImVec4(dangerColor_));
					ImGui::Text("[%s]", loc.get(valid ? "launcher.valid" : "launcher.missing").c_str());
					ImGui::PopStyleColor();
					ImGui::SameLine();
					if (ImGui::SmallButton(loc.get("action.remove").c_str()))
						removePath = e.path;
					if (valid)
					{
						ImGui::SameLine();
						ImGui::PushStyleColor(ImGuiCol_ButtonHovered, toImVec4(dangerColor_));
						if (ImGui::SmallButton(loc.get("action.delete").c_str()))
						{
							delName = e.name;
							delPath = e.path;
						}
						ImGui::PopStyleColor();
					}
					ImGui::TextDisabled("  %s", e.path.c_str());
					ImGui::Separator();
					ImGui::PopID();
				}
				ImGui::EndChild();
				if (!removePath.empty())
				{
					settings_.removeRecentProject(removePath);
					settings_.save();
				}
				if (!delPath.empty())
				{
					showSettingsModal_ = false;
					ImGui::CloseCurrentPopup();
					openDeleteProjectModal(delName, delPath);
				}
			}
			else if (settingsCategory_ == 4) // Modules (Stage 3)
			{
				ImGui::TextUnformatted(loc.get("settings.tab.modules").c_str());
				ImGui::Separator();
				ImGui::TextWrapped("%s", loc.get("settings.modules.desc").c_str());
				ImGui::Spacing();

				for (const EditorModuleDescriptor &m : moduleRegistry_.modules())
				{
					bool vis = moduleRegistry_.isVisible(m.id);
					ImGui::BeginDisabled(!m.closable);
					if (ImGui::Checkbox(loc.get(m.titleKey).c_str(), &vis))
					{
						moduleRegistry_.setVisible(m.id, vis);
						saveModuleVisibilitySettings();
					}
					ImGui::EndDisabled();
				}

				ImGui::Spacing();
				ImGui::Separator();
				if (ImGui::Button(loc.get("settings.modules.restore_all").c_str()))
				{
					moduleRegistry_.resetDefaults();
					saveModuleVisibilitySettings();
				}
			}
			else if (settingsCategory_ == 5) // Shortcuts (Stage 6.5)
			{
				ImGui::TextUnformatted(loc.get("settings.tab.shortcuts").c_str());
				ImGui::Separator();
				ImGui::TextWrapped("%s", loc.get("settings.shortcuts.desc").c_str());

				if (!capturingShortcutId_.empty())
				{
					if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
					{
						capturingShortcutId_.clear();
						shortcutErrorMsg_.clear();
					}
					else
					{
						const ImGuiIO &io = ImGui::GetIO();
						std::string detectedMain;
						for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
						{
							const ImGuiKey ik = static_cast<ImGuiKey>(k);
							if (ImGui::IsKeyPressed(ik, false))
							{
								const std::string tok = imGuiKeyToToken(ik);
								if (!tok.empty())
								{
									detectedMain = tok;
									break;
								}
							}
						}
						if (!detectedMain.empty())
						{
							std::string chordStr;
							if (io.KeyCtrl)
								chordStr += "Ctrl+";
							if (io.KeyShift)
								chordStr += "Shift+";
							if (io.KeyAlt)
								chordStr += "Alt+";
							chordStr += detectedMain;
							const KeyChord nextChord = KeyChord::parse(chordStr);
							std::string conflictId;
							if (shortcutRegistry_.trySetChord(capturingShortcutId_, nextChord, conflictId))
							{
								shortcutErrorMsg_.clear();
								capturingShortcutId_.clear();
								saveShortcutSettings();
							}
							else
							{
								const ShortcutAction *ca = shortcutRegistry_.findAction(conflictId);
								const std::string cname = ca ? loc.get(ca->labelKey) : conflictId;
								shortcutErrorMsg_ = loc.format("settings.shortcuts.conflict", cname);
								capturingShortcutId_.clear();
							}
						}
					}
				}

				if (!shortcutErrorMsg_.empty())
				{
					ImGui::Spacing();
					ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
					ImGui::TextWrapped("%s", shortcutErrorMsg_.c_str());
					ImGui::PopStyleColor();
				}

				ImGui::Spacing();
				ImGui::BeginChild("ShortcutsList", ImVec2(0.0f, -38.0f * appliedUiScale_), false);
				for (const ShortcutAction &act : shortcutRegistry_.actions())
				{
					ImGui::PushID(act.id.c_str());
					const bool listening = (capturingShortcutId_ == act.id);
					ImGui::AlignTextToFramePadding();
					ImGui::TextUnformatted(loc.get(act.labelKey).c_str());

					const std::string btnText = listening ? loc.get("settings.shortcuts.listening") : (act.currentChord.toString() + "  [" + loc.get("settings.shortcuts.rebind") + "]");
					const float bw = std::max(140.0f * appliedUiScale_, ImGui::CalcTextSize(btnText.c_str()).x + 20.0f * appliedUiScale_);
					const float rx = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
					ImGui::SameLine(std::max(180.0f * appliedUiScale_, rx - bw));
					if (listening)
						pushAccentButtonStyle(accentColor_);
					if (ImGui::Button(btnText.c_str(), ImVec2(bw, 0.0f)))
					{
						capturingShortcutId_ = listening ? "" : act.id;
						shortcutErrorMsg_.clear();
					}
					if (listening)
						popAccentButtonStyle();
					ImGui::Separator();
					ImGui::PopID();
				}
				ImGui::EndChild();

				if (ImGui::Button(loc.get("settings.shortcuts.reset_all").c_str()))
				{
					shortcutRegistry_.resetDefaults();
					shortcutErrorMsg_.clear();
					capturingShortcutId_.clear();
					saveShortcutSettings();
				}
			}
		}
		ImGui::EndChild();

		ImGui::Separator();
		ImGui::TextDisabled("%s", loc.get("settings.saved_hint").c_str());
		const float closeW = ImGui::CalcTextSize(loc.get("action.close").c_str()).x + 28.0f * appliedUiScale_;
		const float modalRightX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		ImGui::SameLine(std::max(120.0f, modalRightX - closeW));
		if (ImGui::Button(loc.get("action.close").c_str(), ImVec2(closeW, 0.0f)))
		{
			showSettingsModal_ = false;
			confirmClearRecent_ = false;
			capturingShortcutId_.clear();
			shortcutErrorMsg_.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawUnsavedChangesModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("unsaved.title") + "###UnsavedChangesPopup";
	if (openUnsavedPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openUnsavedPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showUnsavedModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showUnsavedModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showUnsavedModal_ = false;
			pendingAction_ = PendingAction::NONE;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextWrapped("%s", loc.get("unsaved.message").c_str());
		ImGui::Spacing();
		ImGui::Separator();

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("unsaved.save").c_str()))
		{
			if (session_.saveScene())
			{
				const PendingAction act = pendingAction_;
				const std::string path = pendingActionPath_;
				showUnsavedModal_ = false;
				pendingAction_ = PendingAction::NONE;
				ImGui::CloseCurrentPopup();
				executePendingAction(act, path);
			}
		}
		popAccentButtonStyle();

		ImGui::SameLine();
		pushAccentButtonStyle(dangerColor_);
		if (ImGui::Button(loc.get("unsaved.dont_save").c_str()))
		{
			const PendingAction act = pendingAction_;
			const std::string path = pendingActionPath_;
			showUnsavedModal_ = false;
			pendingAction_ = PendingAction::NONE;
			ImGui::CloseCurrentPopup();
			executePendingAction(act, path);
		}
		popAccentButtonStyle();

		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showUnsavedModal_ = false;
			pendingAction_ = PendingAction::NONE;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawNewSceneModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("scene.new_title") + "###NewScenePopup";
	if (openNewScenePopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openNewScenePopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showNewSceneModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showNewSceneModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showNewSceneModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		bool confirm = ImGui::InputText(loc.get("scene.name").c_str(), newSceneNameBuf_, sizeof(newSceneNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (session_.hasProject())
		{
			if (ImGui::InputTextWithHint(loc.get("scene.file_path").c_str(), "scenes/level1.vscene", newScenePathBuf_, sizeof(newScenePathBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
				confirm = true;
		}
		if (!newSceneError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", newSceneError_.c_str());
			ImGui::PopStyleColor();
		}

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("action.create").c_str()) || confirm)
		{
			if (newSceneNameBuf_[0] == '\0')
			{
				newSceneError_ = loc.get("launcher.err_empty_name");
			}
			else if (session_.hasProject())
			{
				if (session_.createSceneFile(newSceneNameBuf_, newScenePathBuf_))
				{
					hasPersistedDirtyState_ = false;
					updateWindowTitle();
					showNewSceneModal_ = false;
					ImGui::CloseCurrentPopup();
				}
				else
				{
					newSceneError_ = loc.get("launcher.err_create_failed");
				}
			}
			else
			{
				session_.newScene(newSceneNameBuf_);
				showNewSceneModal_ = false;
				updateWindowTitle();
				ImGui::CloseCurrentPopup();
			}
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showNewSceneModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawRenameSceneModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("scene.rename_title") + "###RenameScenePopup";
	if (openRenameScenePopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openRenameScenePopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showRenameSceneModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showRenameSceneModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showRenameSceneModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		const bool confirm = ImGui::InputText(loc.get("scene.name").c_str(), renameSceneNameBuf_, sizeof(renameSceneNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (session_.hasProject())
			ImGui::Checkbox(loc.get("scene.rename_file_opt").c_str(), &renameSceneFileAlso_);

		if (!renameSceneError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", renameSceneError_.c_str());
			ImGui::PopStyleColor();
		}

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("action.confirm").c_str()) || confirm)
		{
			if (renameSceneNameBuf_[0] == '\0')
			{
				renameSceneError_ = loc.get("launcher.err_empty_name");
			}
			else
			{
				bool ok = session_.renameScene(renameSceneNameBuf_);
				if (ok && session_.hasProject() && renameSceneFileAlso_ && !session_.currentScenePath().empty())
				{
					const AssetRenameResult r = session_.renameAsset(session_.currentScenePath(), renameSceneNameBuf_);
					if (!r.success)
						renameSceneError_ = r.errorMessage;
				}
				if (ok)
				{
					updateWindowTitle();
					showRenameSceneModal_ = false;
					ImGui::CloseCurrentPopup();
				}
			}
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showRenameSceneModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawRenameAssetModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("asset.rename_title") + "###RenameAssetPopup";
	if (openRenameAssetPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openRenameAssetPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showRenameAssetModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showRenameAssetModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showRenameAssetModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextDisabled("%s", renameAssetOldPath_.c_str());
		const bool confirm = ImGui::InputText(loc.get("asset.new_name").c_str(), renameAssetNewBuf_, sizeof(renameAssetNewBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (!renameAssetError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
			ImGui::TextWrapped("%s", renameAssetError_.c_str());
			ImGui::PopStyleColor();
		}

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("action.confirm").c_str()) || confirm)
		{
			const AssetRenameResult r = session_.renameAsset(renameAssetOldPath_, renameAssetNewBuf_);
			if (r.success)
			{
				selectedAssetPath_ = r.newVirtualPath;
				assetFeedbackMsg_.clear();
				updateWindowTitle();
				showRenameAssetModal_ = false;
				ImGui::CloseCurrentPopup();
			}
			else
			{
				renameAssetError_ = r.errorMessage;
			}
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showRenameAssetModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawExportModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("menu.export") + "###ExportGamePopup";
	if (openExportPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openExportPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 520.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showExportModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showExportModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showExportModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		const float browseW = ImGui::CalcTextSize(loc.get("action.browse").c_str()).x + 24.0f * appliedUiScale_;
		ImGui::TextUnformatted(loc.get("export.output_dir").c_str());
		ImGui::SetNextItemWidth(std::max(160.0f, ImGui::GetContentRegionAvail().x - browseW - ImGui::GetStyle().ItemSpacing.x));
		bool confirm = ImGui::InputText("##ExportOutputDir", exportDirBuf_, sizeof(exportDirBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.browse").c_str(), ImVec2(browseW, 0.0f)))
			pendingDialog_ = DeferredDialogRequest::BROWSE_EXPORT_DIR;

		if (ImGui::InputText(loc.get("export.exe_name").c_str(), exportNameBuf_, sizeof(exportNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
			confirm = true;

		pushAccentButtonStyle(accentColor_);
		if (ImGui::Button(loc.get("export.action").c_str()) || confirm)
		{
			const ExportResult r = session_.exportGame(exportDirBuf_, exportNameBuf_);
			exportStatus_ = r.success ? (loc.get("export.status_success") + r.executablePath) : (loc.get("export.status_failed") + r.errorMessage);
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("export.close").c_str()))
		{
			showExportModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		if (!exportStatus_.empty())
			ImGui::TextWrapped("%s", exportStatus_.c_str());
		ImGui::EndPopup();
	}
}

void EditorApp::drawMissingProjectModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("launcher.missing") + "###MissingProjectPopup";
	if (openMissingProjPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openMissingProjPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showMissingProjModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showMissingProjModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showMissingProjModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextUnformatted(missingProjName_.c_str());
		ImGui::TextDisabled("%s", missingProjPath_.c_str());
		ImGui::Spacing();
		ImGui::TextWrapped("%s", loc.get("launcher.missing_notice").c_str());
		ImGui::Separator();

		pushAccentButtonStyle(dangerColor_);
		if (ImGui::Button(loc.get("action.remove").c_str()))
		{
			settings_.removeRecentProject(missingProjPath_);
			settings_.save();
			showMissingProjModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showMissingProjModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawDeleteProjectModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("project.delete_title") + "###DeleteProjectPopup";
	if (openDeleteProjPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openDeleteProjPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 500.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showDeleteProjModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showDeleteProjModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showDeleteProjModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::PushStyleColor(ImGuiCol_Text, toImVec4(dangerColor_));
		ImGui::TextWrapped(loc.get("project.delete_confirm").c_str(), deleteProjName_.c_str(), deleteProjPath_.c_str());
		ImGui::PopStyleColor();

		if (!deleteProjError_.empty())
		{
			ImGui::Spacing();
			ImGui::TextWrapped("%s", deleteProjError_.c_str());
		}

		ImGui::Separator();
		pushAccentButtonStyle(dangerColor_);
		if (ImGui::Button(loc.get("action.delete").c_str()))
		{
			rhi_.waitIdle();
			if (videoRecorder_.isRecording())
				videoRecorder_.stop();
			tilemapCache_.clear();
			assetManager_.clear();
			const bool wasActive = session_.hasProject() && (Paths::fromUtf8(session_.projectDir()).lexically_normal() == Paths::fromUtf8(deleteProjPath_).lexically_normal());
			const ProjectDeleteResult res = session_.deleteProject(deleteProjPath_, &settings_);
			if (res.success)
			{
				if (wasActive || !session_.hasProject())
				{
					mode_ = EditorMode::PROJECT_MANAGER;
					hasPersistedDirtyState_ = false;
					updateWindowTitle();
				}
				showDeleteProjModal_ = false;
				ImGui::CloseCurrentPopup();
			}
			else
			{
				deleteProjError_ = loc.get("project.delete_failed") + res.errorMessage;
			}
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showDeleteProjModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawDeleteEntityModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("hierarchy.delete_title") + "###DeleteEntityPopup";
	if (openDeleteEntityPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openDeleteEntityPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 440.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showDeleteEntityModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showDeleteEntityModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showDeleteEntityModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextWrapped(loc.get("hierarchy.delete_confirm").c_str(), deleteEntityName_.c_str());
		ImGui::Separator();

		pushAccentButtonStyle(dangerColor_);
		if (ImGui::Button(loc.get("action.delete").c_str()))
		{
			if (deleteEntityTarget_.isValid())
				session_.deleteEntity(deleteEntityTarget_);
			showDeleteEntityModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showDeleteEntityModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawAddScriptModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("entity.add_script_title") + "###AddScriptPopup";
	if (openAddScriptPopup_)
	{
		ImGui::OpenPopup(modalTitle.c_str());
		openAddScriptPopup_ = false;
	}

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showAddScriptModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (!showAddScriptModal_ || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showAddScriptModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextUnformatted(loc.get("entity.script_path").c_str());
		ImGui::SetNextItemWidth(-1.0f);
		const bool confirm = ImGui::InputText("##AddScriptPath", addScriptPathBuf_, sizeof(addScriptPathBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::Separator();

		pushAccentButtonStyle(accentColor_);
		if ((ImGui::Button(loc.get("action.confirm").c_str()) || confirm) && addScriptTarget_.isValid() && addScriptPathBuf_[0] != '\0')
		{
			std::string rel = VFS::normalizePath(addScriptPathBuf_);
			if (!rel.ends_with(".lua"))
				rel += ".lua";
			if (session_.hasProject())
			{
				const std::filesystem::path diskPath = Paths::fromUtf8(session_.resolveProjectPath(rel));
				std::error_code ec;
				if (!std::filesystem::exists(diskPath, ec))
				{
					if (diskPath.has_parent_path())
						std::filesystem::create_directories(diskPath.parent_path(), ec);
					std::ofstream out(diskPath, std::ios::out | std::ios::binary);
					out << "function onStart()\nend\n\nfunction onUpdate(dt)\nend\n";
					out.close();
					session_.scanAssets();
				}
			}
			session_.setComponent(addScriptTarget_, "Script", nlohmann::json{
			                                                      { "script",  { { "pathHint", rel } } },
                                                                  { "enabled", true                    }
            });
			showAddScriptModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		popAccentButtonStyle();
		ImGui::SameLine();
		if (ImGui::Button(loc.get("action.cancel").c_str()))
		{
			showAddScriptModal_ = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

}
