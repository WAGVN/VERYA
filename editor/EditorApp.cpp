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

#ifdef _WIN32
	#define GLFW_EXPOSE_NATIVE_WIN32
	#include <GLFW/glfw3.h>
	#include <GLFW/glfw3native.h>
#endif

namespace verya {

namespace {

void copyToBuffer(char *dst, size_t dstSize, const std::string &src)
{
	if (!dst || dstSize == 0)
		return;
	std::snprintf(dst, dstSize, "%s", src.c_str());
}

void pushAccentButtonStyle(const ImVec4 &base)
{
	const ImVec4 hov(std::min(1.0f, base.x + 0.08f), std::min(1.0f, base.y + 0.08f), std::min(1.0f, base.z + 0.08f), 1.0f);
	const ImVec4 act(std::max(0.0f, base.x - 0.06f), std::max(0.0f, base.y - 0.06f), std::max(0.0f, base.z - 0.06f), 1.0f);
	ImGui::PushStyleColor(ImGuiCol_Button, base);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
}

void popAccentButtonStyle()
{
	ImGui::PopStyleColor(3);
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
		showSettingsModal_ = true;
	if (forceOpenNewProject)
	{
		showNewProjectModal_ = true;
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
	buildBaseThemeStyle();
	applyUiScale();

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
			}

			drawNewProjectModal();
			drawSettingsModal();
			drawUnsavedChangesModal();
			drawNewSceneModal();
			drawRenameSceneModal();
			drawRenameAssetModal();
			drawExportModal();
			drawMissingProjectModal();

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
					frameCbs.submitExtraWorld = [this](Renderer2D &r) {
						submitEditorTilemaps();
						session_.particles().submit(session_.scene(), r, [this](const AssetRef &a, const AssetRef &n) {
							return resolveEditorTexture(a, n);
						});
						if (settings_.data().showViewportGrid)
						{
							const Rectf bounds = editorCamera_.worldBounds();
							const float step = 64.0f;
							const int minX = static_cast<int>(std::floor(bounds.x / step));
							const int maxX = static_cast<int>(std::ceil((bounds.x + bounds.w) / step));
							const int minY = static_cast<int>(std::floor(bounds.y / step));
							const int maxY = static_cast<int>(std::ceil((bounds.y + bounds.h) / step));
							for (int gx = minX; gx <= maxX; ++gx)
							{
								const float wx = gx * step;
								const Color col = (gx == 0) ? Color(0.28f, 0.56f, 0.34f, 0.45f) : Color(1.0f, 1.0f, 1.0f, 0.08f);
								DebugDraw2D::drawLine(r, Vec2(wx, bounds.y), Vec2(wx, bounds.y + bounds.h), col, 1.0f, -90);
							}
							for (int gy = minY; gy <= maxY; ++gy)
							{
								const float wy = gy * step;
								const Color col = (gy == 0) ? Color(0.68f, 0.28f, 0.28f, 0.45f) : Color(1.0f, 1.0f, 1.0f, 0.08f);
								DebugDraw2D::drawLine(r, Vec2(bounds.x, wy), Vec2(bounds.x + bounds.w, wy), col, 1.0f, -90);
							}
						}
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

void EditorApp::buildBaseThemeStyle()
{
	ImGuiStyle &style = ImGui::GetStyle();
	const EditorTheme theme = settings_.data().theme;
	if (theme == EditorTheme::LIGHT_STUDIO)
		ImGui::StyleColorsLight();
	else
		ImGui::StyleColorsDark();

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
		swapchainClearColor_ = ImVec4(0.93f, 0.94f, 0.96f, 1.00f);
		accentColor_ = ImVec4(0.16f, 0.48f, 0.86f, 1.00f);
		dangerColor_ = ImVec4(0.80f, 0.22f, 0.24f, 1.00f);
		successColor_ = ImVec4(0.16f, 0.58f, 0.34f, 1.00f);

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
		c[ImGuiCol_CheckMark] = accentColor_;
		c[ImGuiCol_SliderGrab] = accentColor_;
		c[ImGuiCol_DockingPreview] = ImVec4(0.18f, 0.50f, 0.88f, 0.45f);
	}
	else if (theme == EditorTheme::MIDNIGHT_BLUE)
	{
		swapchainClearColor_ = ImVec4(0.06f, 0.08f, 0.13f, 1.00f);
		accentColor_ = ImVec4(0.26f, 0.54f, 0.95f, 1.00f);
		dangerColor_ = ImVec4(0.78f, 0.25f, 0.28f, 1.00f);
		successColor_ = ImVec4(0.18f, 0.60f, 0.40f, 1.00f);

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
		c[ImGuiCol_CheckMark] = accentColor_;
		c[ImGuiCol_SliderGrab] = accentColor_;
		c[ImGuiCol_DockingPreview] = ImVec4(0.26f, 0.54f, 0.92f, 0.70f);
	}
	else // DARK_SLATE
	{
		swapchainClearColor_ = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
		accentColor_ = ImVec4(0.23f, 0.52f, 0.88f, 1.00f);
		dangerColor_ = ImVec4(0.76f, 0.24f, 0.24f, 1.00f);
		successColor_ = ImVec4(0.18f, 0.56f, 0.34f, 1.00f);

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
		c[ImGuiCol_CheckMark] = accentColor_;
		c[ImGuiCol_SliderGrab] = accentColor_;
		c[ImGuiCol_DockingPreview] = ImVec4(0.26f, 0.54f, 0.88f, 0.70f);
	}

	if (usingTtfFont_)
		style.FontSizeBase = 17.0f;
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

void EditorApp::handleShortcuts()
{
	ImGuiIO &io = ImGui::GetIO();
	if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
		window_.toggleFullscreen();

	if (io.WantTextInput)
		return;

	if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Comma, false))
	{
		copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
		copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
		showSettingsModal_ = true;
		return;
	}

	if (mode_ == EditorMode::WORKSPACE && io.KeyCtrl)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_S, false) && session_.hasProject())
			session_.saveScene();
		else if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
			session_.undo();
		else if (ImGui::IsKeyPressed(ImGuiKey_Y, false))
			session_.redo();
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
	const ImGuiID id = static_cast<ImGuiID>(dockspaceId);
	ImGui::DockBuilderRemoveNode(id);
	ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(id, ImGui::GetMainViewport()->WorkSize);

	ImGuiID dockMain = id;
	ImGuiID dockLeft = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.20f, nullptr, &dockMain);
	ImGuiID dockRight = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.29f, nullptr, &dockMain);
	ImGuiID dockLeftTop = 0;
	ImGuiID dockLeftBot = 0;
	ImGui::DockBuilderSplitNode(dockLeft, ImGuiDir_Down, 0.42f, &dockLeftBot, &dockLeftTop);

	ImGuiID dockRightTop = 0;
	ImGuiID dockRightBot = 0;
	ImGui::DockBuilderSplitNode(dockRight, ImGuiDir_Down, 0.34f, &dockRightBot, &dockRightTop);

	ImGuiID dockCenterTop = 0;
	ImGuiID dockCenterBot = 0;
	ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.26f, &dockCenterBot, &dockCenterTop);

	ImGui::DockBuilderDockWindow((loc.get("panel.hierarchy") + "###Hierarchy").c_str(), dockLeftTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.assets") + "###Assets").c_str(), dockLeftBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.viewport") + "###Viewport").c_str(), dockCenterTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.console") + "###Console").c_str(), dockCenterBot);
	ImGui::DockBuilderDockWindow((loc.get("panel.inspector") + "###Inspector").c_str(), dockRightTop);
	ImGui::DockBuilderDockWindow((loc.get("panel.profiler") + "###Profiler").c_str(), dockRightBot);
	ImGui::DockBuilderFinish(id);
}

void EditorApp::ensureViewportRenderTargets(uint32 w, uint32 h)
{
	const uint32 cw = std::clamp(w, 64u, 8192u);
	const uint32 ch = std::clamp(h, 64u, 8192u);
	if (pipeline_.finalRT().isValid() && pipeline_.finalRT().width() == cw && pipeline_.finalRT().height() == ch)
		return;

	rhi_.waitIdle();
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
			break;
		case PendingAction::OPEN_PROJECT_DIALOG:
			promptOpenProjectDialog();
			break;
		case PendingAction::OPEN_PROJECT_PATH:
			enterWorkspaceWithProject(targetPath);
			break;
		case PendingAction::RETURN_TO_LAUNCHER:
			rhi_.waitIdle();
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

bool EditorApp::drawGearIconButton(const char *id, float heightPx, const char *tooltip)
{
	const ImVec2 btnSize(heightPx, heightPx);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
	const bool clicked = ImGui::Button(id, btnSize);
	ImGui::PopStyleVar();

	if (ImGui::IsItemHovered() && tooltip && tooltip[0] != '\0')
		ImGui::SetTooltip("%s", tooltip);

	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 bmin = ImGui::GetItemRectMin();
	const ImVec2 bmax = ImGui::GetItemRectMax();
	const ImVec2 center((bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f);
	const float radius = std::min(bmax.x - bmin.x, bmax.y - bmin.y) * 0.28f;
	const ImU32 iconCol = ImGui::GetColorU32(ImGuiCol_Text);

	dl->AddCircle(center, radius * 0.72f, iconCol, 16, std::max(1.5f, radius * 0.24f));
	for (int t = 0; t < 8; ++t)
	{
		const float ang = static_cast<float>(t) * (3.14159265f * 0.25f);
		const float cs = std::cos(ang);
		const float sn = std::sin(ang);
		const ImVec2 p0(center.x + cs * radius * 0.78f, center.y + sn * radius * 0.78f);
		const ImVec2 p1(center.x + cs * radius * 1.24f, center.y + sn * radius * 1.24f);
		dl->AddLine(p0, p1, iconCol, std::max(1.6f, radius * 0.28f));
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
		dl->AddRectFilled(cur, ImVec2(cur.x + badgeSz, cur.y + badgeSz), ImGui::GetColorU32(accentColor_), 8.0f * appliedUiScale_);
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

		const float gearSize = 34.0f * appliedUiScale_;
		const float headerRightX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		ImGui::SameLine(std::max(100.0f, headerRightX - gearSize));
		if (drawGearIconButton("##LauncherSettingsGear", gearSize, loc.get("settings.tooltip").c_str()))
		{
			copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
			copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
			showSettingsModal_ = true;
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
				ImGui::PushStyleColor(ImGuiCol_Text, dangerColor_);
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
						const float removeW = ImGui::CalcTextSize(loc.get("action.remove").c_str()).x + 24.0f * appliedUiScale_;
						const float clickW = std::max(80.0f, ImGui::GetContentRegionAvail().x - removeW - ImGui::GetStyle().ItemSpacing.x);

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
							ImGui::PushStyleColor(ImGuiCol_Text, valid ? successColor_ : dangerColor_);
							ImGui::Text("[%s]", loc.get(valid ? "launcher.valid" : "launcher.missing").c_str());
							ImGui::PopStyleColor();

							ImGui::TextDisabled("%s", entry.path.c_str());
							if (!entry.lastOpenedDisplay.empty())
								ImGui::TextDisabled("%s: %s", loc.get("launcher.last_opened").c_str(), entry.lastOpenedDisplay.c_str());
						}
						ImGui::EndChild();

						ImGui::SameLine();
						ImGui::SetCursorPosY(std::max(cardPadY, (cardH - ImGui::GetFrameHeight()) * 0.5f));
						ImGui::PushStyleColor(ImGuiCol_ButtonHovered, dangerColor_);
						if (ImGui::Button(loc.get("action.remove").c_str(), ImVec2(removeW, 0.0f)))
							pendingRemove = entry.path;
						ImGui::PopStyleColor();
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
				if (!pendingMissingPath.empty())
				{
					missingProjPath_ = pendingMissingPath;
					missingProjName_ = pendingMissingName;
					showMissingProjModal_ = true;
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
			}
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("menu.export").c_str(), nullptr, false, session_.hasProject()))
			{
				syncExportBufferFromSettings();
				exportStatus_.clear();
				showExportModal_ = true;
			}
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("action.settings").c_str(), "Ctrl+,"))
			{
				copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
				copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
				showSettingsModal_ = true;
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(loc.get("menu.edit").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.undo").c_str(), "Ctrl+Z", false, session_.commandBus().canUndo()))
				session_.undo();
			if (ImGui::MenuItem(loc.get("action.redo").c_str(), "Ctrl+Y", false, session_.commandBus().canRedo()))
				session_.redo();
			ImGui::Separator();
			if (ImGui::MenuItem(loc.get("action.settings").c_str(), "Ctrl+,"))
			{
				copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
				copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
				showSettingsModal_ = true;
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu(loc.get("menu.view").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.fullscreen").c_str(), "F11", window_.isFullscreen()))
				window_.toggleFullscreen();
			if (ImGui::MenuItem(loc.get("action.reset_layout").c_str()))
				resetDockRequested_ = true;
			ImGui::EndMenu();
		}

		ImGui::Separator();
		if (session_.playState() != PlayState::PLAYING)
		{
			pushAccentButtonStyle(successColor_);
			if (ImGui::Button(loc.get("action.play").c_str()))
				session_.play();
			popAccentButtonStyle();
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.44f, 0.14f, 1.0f));
			if (ImGui::Button(loc.get("action.pause").c_str()))
				session_.pause();
			ImGui::PopStyleColor();
		}
		if (ImGui::Button(loc.get("action.stop").c_str()))
			session_.stop();
		if (ImGui::Button(loc.get("action.step").c_str()))
			session_.stepSimulation(1.0f / 60.0f);

		ImGui::Separator();
		ImGui::TextDisabled(loc.get("status.scene").c_str(), session_.scene().name().c_str(), clock_.fps());

		const float gearBtnSz = ImGui::GetFrameHeight();
		const float rightX = ImGui::GetWindowWidth() - gearBtnSz - 8.0f * appliedUiScale_;
		if (rightX > ImGui::GetCursorPosX() + 10.0f)
			ImGui::SetCursorPosX(rightX);
		if (drawGearIconButton("##MenuBarSettingsGear", gearBtnSz, loc.get("settings.tooltip").c_str()))
		{
			copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
			copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
			showSettingsModal_ = true;
		}
		ImGui::EndMainMenuBar();
	}
}

void EditorApp::drawViewportPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.viewport") + "###Viewport";
	if (ImGui::Begin(title.c_str()))
	{
		ImGui::Checkbox(loc.get("viewport.colliders").c_str(), &session_.debugDrawFlags().colliders);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.lights").c_str(), &session_.debugDrawFlags().lights);
		ImGui::SameLine();
		ImGui::Checkbox(loc.get("viewport.occluders").c_str(), &session_.debugDrawFlags().occluders);
		ImGui::SameLine();
		if (ImGui::SmallButton(loc.get("viewport.reset_camera").c_str()))
		{
			editorCamera_.setPosition(Vec2(0.0f));
			editorCamera_.setZoom(1.0f);
		}
		ImGui::SameLine();
		const auto &st = pipeline_.renderer().lastStats();
		ImGui::TextDisabled(loc.get("viewport.stats").c_str(), editorCamera_.zoom() * 100.0f, st.drawCalls, st.emittedQuads, st.culledSprites);

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		if (avail.x > 16.0f && avail.y > 16.0f)
		{
			const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
			const float sx = fbScale.x > 0.0f ? fbScale.x : 1.0f;
			const float sy = fbScale.y > 0.0f ? fbScale.y : 1.0f;
			desiredVpW_ = std::clamp(static_cast<uint32>(std::ceil(avail.x * sx)), 64u, 8192u);
			desiredVpH_ = std::clamp(static_cast<uint32>(std::ceil(avail.y * sy)), 64u, 8192u);
		}

		if (avail.x > 4.0f && avail.y > 4.0f && pipeline_.finalRT().colorTexture())
		{
			const ImVec2 imgMin = ImGui::GetCursorScreenPos();
			ImGui::Image(reinterpret_cast<ImTextureID>(pipeline_.finalRT().colorTexture()), avail);
			if (ImGui::IsItemHovered())
			{
				const float wheel = ImGui::GetIO().MouseWheel;
				if (wheel != 0.0f)
					editorCamera_.setZoom(std::clamp(editorCamera_.zoom() * (1.0f + wheel * 0.1f), 0.1f, 10.0f));
				if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right))
				{
					const ImVec2 delta = ImGui::GetIO().MouseDelta;
					const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
					editorCamera_.setPosition(editorCamera_.position() + Vec2(-delta.x * fbScale.x, delta.y * fbScale.y) / editorCamera_.zoom());
				}
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					const ImVec2 mp = ImGui::GetIO().MousePos;
					const ImVec2 fbScale = ImGui::GetIO().DisplayFramebufferScale;
					const Vec2 worldClick = editorCamera_.screenToWorld(Vec2((mp.x - imgMin.x) * fbScale.x, (mp.y - imgMin.y) * fbScale.y));
					const auto &reg = session_.scene().registry();
					Entity picked = INVALID_ENTITY;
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
						if (const auto *spr = reg.tryGet<SpriteComponent>(ent))
							halfSize = spr->size * 0.5f;
						halfSize.x *= std::max(0.05f, std::abs(scl.x));
						halfSize.y *= std::max(0.05f, std::abs(scl.y));

						const Vec2 delta = worldClick - pos;
						const float rad = -rotDeg * DEG_TO_RAD;
						const float c = std::cos(rad);
						const float s = std::sin(rad);
						const Vec2 localHit(delta.x * c - delta.y * s, delta.x * s + delta.y * c);
						if (std::abs(localHit.x) <= halfSize.x && std::abs(localHit.y) <= halfSize.y)
							picked = ent;
					});
					if (picked.isValid())
						session_.setSelectedEntity(picked);
				}
			}
		}
	}
	ImGui::End();
}

void EditorApp::drawHierarchyPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.hierarchy") + "###Hierarchy";
	if (ImGui::Begin(title.c_str()))
	{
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
			session_.deleteEntity(session_.selectedEntity());
		ImGui::EndDisabled();

		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##HierSearch", loc.get("hierarchy.search").c_str(), hierarchySearchBuf_, sizeof(hierarchySearchBuf_));
		ImGui::Separator();

		// Scene root row (supports Rename Scene context menu)
		ImGui::AlignTextToFramePadding();
		ImGui::Text("[%s] %s", loc.get("menu.scene").c_str(), session_.scene().name().c_str());
		ImGui::SameLine();
		if (ImGui::SmallButton(loc.get("action.rename").c_str()))
		{
			copyToBuffer(renameSceneNameBuf_, sizeof(renameSceneNameBuf_), session_.scene().name());
			renameSceneError_.clear();
			showRenameSceneModal_ = true;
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
		for (Entity e : ents)
		{
			const auto *tag = session_.scene().registry().tryGet<TagComponent>(e);
			const std::string name = tag ? tag->name : loc.get("common.entity");
			if (hierarchySearchBuf_[0] != '\0' && name.find(hierarchySearchBuf_) == std::string::npos)
				continue;
			const std::string label = "  " + name + "##" + std::to_string(e.raw());
			if (ImGui::Selectable(label.c_str(), session_.selectedEntity() == e))
				session_.setSelectedEntity(e);
			if (ImGui::BeginPopupContextItem())
			{
				session_.setSelectedEntity(e);
				if (ImGui::MenuItem(loc.get("hierarchy.rename_entity").c_str()))
				{
					copyToBuffer(renameEntityBuf_, sizeof(renameEntityBuf_), name);
					renameEntityTarget_ = e;
					openRenameEntityPopup_ = true;
				}
				if (ImGui::MenuItem(loc.get("entity.delete").c_str()))
					session_.deleteEntity(e);
				ImGui::EndPopup();
			}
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
}

void EditorApp::drawInspectorPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.inspector") + "###Inspector";
	if (ImGui::Begin(title.c_str()))
	{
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
}

void EditorApp::drawAssetBrowserPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.assets") + "###Assets";
	if (ImGui::Begin(title.c_str()))
	{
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
			ImGui::PushStyleColor(ImGuiCol_Text, assetFeedbackIsError_ ? dangerColor_ : successColor_);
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
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && rec.type == AssetType::SCENE)
					requestGuardedAction(PendingAction::OPEN_SCENE_PATH, rec.virtualPath);
			}
			if (ImGui::BeginPopupContextItem())
			{
				selectedAssetPath_ = rec.virtualPath;
				if (rec.type == AssetType::SCENE && ImGui::MenuItem(loc.get("asset.open_scene").c_str()))
					requestGuardedAction(PendingAction::OPEN_SCENE_PATH, rec.virtualPath);
				if (ImGui::MenuItem(loc.get("asset.rename").c_str()))
				{
					renameAssetOldPath_ = rec.virtualPath;
					copyToBuffer(renameAssetNewBuf_, sizeof(renameAssetNewBuf_), Paths::toUtf8(Paths::fromUtf8(rec.virtualPath).filename()));
					renameAssetError_.clear();
					showRenameAssetModal_ = true;
				}
				ImGui::EndPopup();
			}
		}
		ImGui::EndChild();
	}
	ImGui::End();
}

void EditorApp::drawConsolePanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.console") + "###Console";
	if (ImGui::Begin(title.c_str()))
	{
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
}

void EditorApp::drawProfilerPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.profiler") + "###Profiler";
	if (ImGui::Begin(title.c_str()))
	{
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
}

void EditorApp::drawNewProjectModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("action.new_project") + "###NewProjectPopup";
	if (showNewProjectModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 540.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));

	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showNewProjectModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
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
			ImGui::PushStyleColor(ImGuiCol_Text, dangerColor_);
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
	if (showSettingsModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float w = std::min(vp->WorkSize.x * 0.88f, 760.0f * appliedUiScale_);
	const float h = std::min(vp->WorkSize.y * 0.86f, 520.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Appearing);

	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showSettingsModal_, ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showSettingsModal_ = false;
			confirmClearRecent_ = false;
			ImGui::CloseCurrentPopup();
		}

		const float bodyH = std::max(140.0f, ImGui::GetContentRegionAvail().y - 42.0f * appliedUiScale_);
		const float navW = 160.0f * appliedUiScale_;

		if (ImGui::BeginChild("SettingsNav", ImVec2(navW, bodyH), true))
		{
			const char *tabKeys[] = {
				"settings.tab.general",
				"settings.tab.appearance",
				"settings.tab.paths",
				"settings.tab.projects"
			};
			for (int i = 0; i < 4; ++i)
			{
				if (ImGui::Selectable(loc.get(tabKeys[i]).c_str(), settingsCategory_ == i))
				{
					settingsCategory_ = i;
					confirmClearRecent_ = false;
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
				if (ImGui::Button(loc.get("settings.reset_defaults").c_str()))
				{
					settings_.resetPreferences();
					loc.setLanguageByCode(settings_.data().language);
					buildBaseThemeStyle();
					applyUiScale();
					copyToBuffer(settingsDefaultProjBuf_, sizeof(settingsDefaultProjBuf_), settings_.data().defaultProjectDir);
					copyToBuffer(settingsDefaultExportBuf_, sizeof(settingsDefaultExportBuf_), settings_.data().defaultExportDir);
					syncExportBufferFromSettings();
					settings_.save();
					updateWindowTitle();
				}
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
					ImGui::PushStyleColor(ImGuiCol_ButtonHovered, dangerColor_);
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
				for (size_t i = 0; i < settings_.data().recentProjects.size(); ++i)
				{
					const RecentProjectEntry &e = settings_.data().recentProjects[i];
					const bool valid = EditorSettings::isProjectValid(e.path);
					ImGui::PushID(static_cast<int>(i));
					ImGui::TextUnformatted(e.name.c_str());
					ImGui::SameLine();
					ImGui::PushStyleColor(ImGuiCol_Text, valid ? successColor_ : dangerColor_);
					ImGui::Text("[%s]", loc.get(valid ? "launcher.valid" : "launcher.missing").c_str());
					ImGui::PopStyleColor();
					ImGui::SameLine();
					if (ImGui::SmallButton(loc.get("action.remove").c_str()))
						removePath = e.path;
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
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void EditorApp::drawUnsavedChangesModal()
{
	auto &loc = Localization::instance();
	const std::string modalTitle = loc.get("unsaved.title") + "###UnsavedChangesPopup";
	if (showUnsavedModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showUnsavedModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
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
	if (showNewSceneModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showNewSceneModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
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
			ImGui::PushStyleColor(ImGuiCol_Text, dangerColor_);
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
	if (showRenameSceneModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showRenameSceneModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showRenameSceneModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		const bool confirm = ImGui::InputText(loc.get("scene.name").c_str(), renameSceneNameBuf_, sizeof(renameSceneNameBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (session_.hasProject())
			ImGui::Checkbox(loc.get("scene.rename_file_opt").c_str(), &renameSceneFileAlso_);

		if (!renameSceneError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, dangerColor_);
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
	if (showRenameAssetModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showRenameAssetModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			showRenameAssetModal_ = false;
			ImGui::CloseCurrentPopup();
		}

		ImGui::TextDisabled("%s", renameAssetOldPath_.c_str());
		const bool confirm = ImGui::InputText(loc.get("asset.new_name").c_str(), renameAssetNewBuf_, sizeof(renameAssetNewBuf_), ImGuiInputTextFlags_EnterReturnsTrue);
		if (!renameAssetError_.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, dangerColor_);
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
	if (showExportModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 520.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showExportModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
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
	if (showMissingProjModal_)
		ImGui::OpenPopup(modalTitle.c_str());

	const ImGuiViewport *vp = ImGui::GetMainViewport();
	const float modalW = std::min(vp->WorkSize.x * 0.86f, 460.0f * appliedUiScale_);
	ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0.0f), ImVec2(modalW, vp->WorkSize.y * 0.85f));
	if (ImGui::BeginPopupModal(modalTitle.c_str(), &showMissingProjModal_, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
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

}
