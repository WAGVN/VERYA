#include "EditorApp.h"
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/TilemapLoader.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_internal.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <cmath>
#include <filesystem>

namespace verya {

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
	}

	if (!openProjDir.empty())
	{
		session_.openProject(openProjDir);
	}
	else
	{
		session_.newScene("EditorScene");
		const Entity cam = session_.createEntity("MainCamera");
		session_.setComponent(cam, "Camera2D", nlohmann::json{
		                                           { "primary", true },
                                                   { "zoom",    1.0f }
        });
		const Entity sample = session_.createEntity("WelcomeSprite");
		session_.setComponent(sample, "Sprite", nlohmann::json{
		                                            { "size", { 96.0f, 96.0f }              },
                                                    { "tint", { 0.25f, 0.68f, 0.98f, 1.0f } }
        });
		session_.setComponent(sample, "ShadowCaster2D", nlohmann::json{
		                                                    { "type",     0                },
                                                            { "baseSize", { 72.0f, 24.0f } }
        });
		session_.setComponent(sample, "Light2D", nlohmann::json{
		                                             { "type",      0      },
                                                     { "radius",    280.0f },
                                                     { "intensity", 1.8f   }
        });
		session_.setSelectedEntity(sample);
	}

	WindowDesc winDesc;
	winDesc.title = Localization::instance().get("editor.title");
	winDesc.width = 1440;
	winDesc.height = 900;
	winDesc.visible = (smokeFrames < 0);
	if (!window_.create(winDesc))
		return 1;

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
	applyEditorTheme();

	// Load CJK font so Simplified Chinese & English render crisply (ImGui 1.92 loads glyphs dynamically)
	const std::string cjkFont = SDFFont::findSystemCJKFontPath();
	if (!cjkFont.empty())
		io.Fonts->AddFontFromFileTTF(cjkFont.c_str(), 17.0f);
	else
		io.Fonts->AddFontDefault();

	ImGui_ImplGlfw_InitForVulkan(window_.nativeHandle(), true);

	{
		pipeline_.initialize(rhi_.device(), rhi_.commandList());
		imguiBackend_.initialize(rhi_.device(), rhi_.commandList());
		defaultFont_ = std::make_unique<SDFFont>();
		defaultFont_->loadFromFile("", 28.0f, 1024);
		uploadCmd_ = rhi_.device()->createCommandList();

		ensureViewportRenderTargets(desiredVpW_, desiredVpH_);

		int frame = 0;
		float hotReloadAccum = 0.0f;
		while (!window_.shouldClose())
		{
			window_.pollEvents();
			const float dt = clock_.tick();
			frameTimeHistory_[frameHistoryIdx_] = dt * 1000.0f;
			frameHistoryIdx_ = (frameHistoryIdx_ + 1) % frameTimeHistory_.size();

			hotReloadAccum += dt;
			if (hotReloadAccum >= 0.25f)
			{
				hotReloadAccum = 0.0f;
				session_.hotReload().poll(session_.assetDb(), nullptr, [&](const std::string &vpath, AssetType type) {
					const std::string norm = VFS::normalizePath(vpath);
					if (type == AssetType::TEXTURE)
					{
						rhi_.waitIdle();
						textureCache_.erase(norm);
						hintTexCache_.erase(vpath);
						hintTexCache_.erase(norm);
						const UUID u = session_.assetDb().findUuidByPath(norm);
						if (u.isValid())
							uuidTexCache_.erase(u);
					}
					else if (type == AssetType::SCRIPT)
					{
						session_.lua().reloadScript(norm);
					}
				});
			}

			if (window_.consumeResizedFlag() && !window_.isMinimized())
				rhi_.resizeSwapchain(window_.framebufferWidth(), window_.framebufferHeight());

			ensureViewportRenderTargets(desiredVpW_, desiredVpH_);

			if (session_.playState() == PlayState::PLAYING)
				session_.stepSimulation(dt);

			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();

			const ImGuiID dockId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
			if (!dockLayoutInitialized_)
			{
				dockLayoutInitialized_ = true;
				if (!ImGui::DockBuilderGetNode(dockId) || !ImGui::DockBuilderGetNode(dockId)->IsSplitNode())
					setupDefaultDockLayout(dockId);
			}

			drawMenuBar();
			drawViewportPanel();
			drawHierarchyPanel();
			drawInspectorPanel();
			drawAssetBrowserPanel();
			drawConsolePanel();
			drawProfilerPanel();
			drawExportModal();

			ImGui::Render();

			if (!window_.isMinimized() && rhi_.beginFrame())
			{
				auto *cmd = rhi_.commandList();
				cmd->open();

				// 1. Render Scene into offscreen Viewport RenderTarget2D via unified RenderPipeline2D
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
					if (showGrid_)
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

				// 2. Render ImGui docking UI (directly to RGBA8 capture target if taking screenshot, else backbuffer)
				const bool captureThisFrame = !screenshotPath.empty() && ((smokeFrames > 0 && frame == smokeFrames - 1) || (smokeFrames < 0 && frame == 2));
				if (captureThisFrame)
				{
					const uint32 sw = rhi_.swapchainWidth();
					const uint32 sh = rhi_.swapchainHeight();
					if (screenshotRT_.width() != sw || screenshotRT_.height() != sh)
						screenshotRT_.create(rhi_.device(), sw, sh, nvrhi::Format::RGBA8_UNORM, "EditorScreenshotRT");
					nvrhi::utils::ClearColorAttachment(cmd, screenshotRT_.framebuffer(), 0, nvrhi::Color(0.09f, 0.10f, 0.12f, 1.0f));
					imguiBackend_.renderDrawData(ImGui::GetDrawData(), cmd, screenshotRT_.framebuffer());
					cmd->copyTexture(rhi_.currentBackbuffer(), nvrhi::TextureSlice(), screenshotRT_.colorTexture(), nvrhi::TextureSlice());
				}
				else
				{
					nvrhi::utils::ClearColorAttachment(cmd, rhi_.currentBackbufferFramebuffer(), 0, nvrhi::Color(0.09f, 0.10f, 0.12f, 1.0f));
					imguiBackend_.renderDrawData(ImGui::GetDrawData(), cmd, rhi_.currentBackbufferFramebuffer());
				}

				cmd->close();
				rhi_.device()->executeCommandList(cmd);
				rhi_.endFrame();

				if (captureThisFrame)
					Renderer2D::saveRenderTargetPNG(rhi_.device(), cmd, screenshotRT_, screenshotPath);
			}

			++frame;
			if (smokeFrames >= 0 && frame >= smokeFrames)
				break;
		}

		rhi_.waitIdle();
		tilemapCache_.clear();
		uuidTexCache_.clear();
		hintTexCache_.clear();
		textureCache_.clear();
		uploadCmd_ = nullptr;
		defaultFont_.reset();
		screenshotRT_ = RenderTarget2D();
		imguiBackend_.shutdown();
		pipeline_.shutdown();
	}

	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	rhi_.shutdown();
	window_.destroy();
	return 0;
}

///////////////////////////////////////////////////////////
// PRIVATE FUNCTIONS
///////////////////////////////////////////////////////////

void EditorApp::applyEditorTheme()
{
	ImGui::StyleColorsDark();
	ImGuiStyle &style = ImGui::GetStyle();
	style.WindowPadding = ImVec2(8.0f, 8.0f);
	style.FramePadding = ImVec2(8.0f, 4.0f);
	style.ItemSpacing = ImVec2(8.0f, 5.0f);
	style.ScrollbarSize = 12.0f;
	style.WindowRounding = 5.0f;
	style.ChildRounding = 4.0f;
	style.FrameRounding = 4.0f;
	style.PopupRounding = 4.0f;
	style.TabRounding = 4.0f;
	style.WindowBorderSize = 1.0f;
	style.FrameBorderSize = 1.0f;

	ImVec4 *c = style.Colors;
	c[ImGuiCol_WindowBg] = ImVec4(0.11f, 0.12f, 0.15f, 1.00f);
	c[ImGuiCol_ChildBg] = ImVec4(0.10f, 0.11f, 0.14f, 1.00f);
	c[ImGuiCol_PopupBg] = ImVec4(0.13f, 0.14f, 0.18f, 0.98f);
	c[ImGuiCol_Border] = ImVec4(0.22f, 0.25f, 0.31f, 0.85f);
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
	c[ImGuiCol_CheckMark] = ImVec4(0.32f, 0.64f, 0.98f, 1.00f);
	c[ImGuiCol_SliderGrab] = ImVec4(0.32f, 0.64f, 0.98f, 0.90f);
	c[ImGuiCol_DockingPreview] = ImVec4(0.26f, 0.54f, 0.88f, 0.70f);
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
	const std::string profTitle = (loc.language() == Language::ZH_CN) ? "性能分析###Profiler" : "Profiler###Profiler";
	ImGui::DockBuilderDockWindow(profTitle.c_str(), dockRightBot);
	ImGui::DockBuilderFinish(id);
}

void EditorApp::ensureViewportRenderTargets(uint32 w, uint32 h)
{
	const uint32 cw = std::clamp(w, 64u, 4096u);
	const uint32 ch = std::clamp(h, 64u, 4096u);
	if (pipeline_.finalRT().isValid() && pipeline_.finalRT().width() == cw && pipeline_.finalRT().height() == ch)
		return;

	rhi_.waitIdle();
	pipeline_.ensureSize(cw, ch, nvrhi::Format::RGBA8_UNORM);
}

Texture2D *EditorApp::loadTextureByPath(const std::string &vpath)
{
	if (vpath.empty())
		return nullptr;
	auto it = textureCache_.find(vpath);
	if (it != textureCache_.end())
		return it->second.get();

	std::vector<uint8> bytes;
	if (!session_.vfs().readBytes(vpath, bytes))
	{
		textureCache_[vpath] = nullptr;
		return nullptr;
	}
	auto tex = std::make_unique<Texture2D>();
	if (!tex->loadFromMemory(rhi_.device(), uploadCmd_.Get(), bytes.data(), bytes.size(), TextureFilter::NEAREST, vpath))
	{
		textureCache_[vpath] = nullptr;
		return nullptr;
	}
	auto *raw = tex.get();
	textureCache_[vpath] = std::move(tex);
	return raw;
}

ResolvedSpriteTextures EditorApp::resolveEditorTexture(const AssetRef &albedoRef, const AssetRef &normalRef)
{
	ResolvedSpriteTextures out;
	auto fetch = [&](const AssetRef &ref) -> Texture2D * {
		if (ref.uuid.isValid())
		{
			auto uit = uuidTexCache_.find(ref.uuid);
			if (uit != uuidTexCache_.end())
				return uit->second;
			Texture2D *tex = loadTextureByPath(session_.assetDb().resolvePath(ref));
			uuidTexCache_[ref.uuid] = tex;
			return tex;
		}
		if (!ref.pathHint.empty())
		{
			auto hit = hintTexCache_.find(ref.pathHint);
			if (hit != hintTexCache_.end())
				return hit->second;
			Texture2D *tex = loadTextureByPath(session_.assetDb().resolvePath(ref));
			hintTexCache_[ref.pathHint] = tex;
			return tex;
		}
		return nullptr;
	};

	if (auto *a = fetch(albedoRef))
	{
		out.albedo = a->handle();
		out.sampler = a->sampler();
		out.pixelSize = Vec2(static_cast<float>(a->width()), static_cast<float>(a->height()));
	}
	if (auto *n = fetch(normalRef))
		out.normal = n->handle();
	return out;
}

void EditorApp::submitEditorTilemaps()
{
	const auto &reg = session_.scene().registry();
	const Rectf camBounds = editorCamera_.worldBounds();
	reg.each<TilemapComponent>([&](Entity ent, const TilemapComponent &tm) {
		if (!tm.visible)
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
		const Vec2 mapOffset = tr ? tr->position : Vec2(0.0f);
		const Rectf localBounds(camBounds.x - mapOffset.x, camBounds.y - mapOffset.y, camBounds.w, camBounds.h);
		entry.streamer.update(localBounds, tm.activeRadiusChunks, tm.sortLayer, [&](const TilesetInfo &ts) -> ResolvedSpriteTextures {
			ResolvedSpriteTextures res;
			if (Texture2D *t = loadTextureByPath(VFS::normalizePath(ts.imagePath)))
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

void EditorApp::drawMenuBar()
{
	auto &loc = Localization::instance();
	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu(loc.get("menu.file").c_str()))
		{
			if (ImGui::MenuItem(loc.get("action.new_scene").c_str()))
				session_.newScene("NewScene");
			if (ImGui::MenuItem(loc.get("action.save_scene").c_str()))
				session_.saveScene();
			if (ImGui::MenuItem(loc.get("menu.export").c_str()))
				showExportModal_ = true;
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
		if (ImGui::BeginMenu(loc.get("menu.language").c_str()))
		{
			if (ImGui::MenuItem("English", nullptr, loc.language() == Language::EN))
			{
				loc.setLanguage(Language::EN);
				window_.setTitle(loc.get("editor.title"));
			}
			if (ImGui::MenuItem("简体中文", nullptr, loc.language() == Language::ZH_CN))
			{
				loc.setLanguage(Language::ZH_CN);
				window_.setTitle(loc.get("editor.title"));
			}
			ImGui::EndMenu();
		}

		ImGui::Separator();
		if (session_.playState() != PlayState::PLAYING)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.45f, 0.25f, 1.0f));
			if (ImGui::Button(loc.get("action.play").c_str()))
				session_.play();
			ImGui::PopStyleColor();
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
		ImGui::TextDisabled("Scene: %s | %.0f FPS", session_.scene().name().c_str(), clock_.fps());
		ImGui::EndMainMenuBar();
	}
}

void EditorApp::drawViewportPanel()
{
	auto &loc = Localization::instance();
	const std::string title = loc.get("panel.viewport") + "###Viewport";
	if (ImGui::Begin(title.c_str()))
	{
		ImGui::Checkbox("Grid", &showGrid_);
		ImGui::SameLine();
		ImGui::Checkbox("Colliders", &session_.debugDrawFlags().colliders);
		ImGui::SameLine();
		ImGui::Checkbox("Lights", &session_.debugDrawFlags().lights);
		ImGui::SameLine();
		ImGui::Checkbox("Occluders", &session_.debugDrawFlags().occluders);
		ImGui::SameLine();
		if (ImGui::SmallButton("Reset Cam"))
		{
			editorCamera_.setPosition(Vec2(0.0f));
			editorCamera_.setZoom(1.0f);
		}
		ImGui::SameLine();
		const auto &st = pipeline_.renderer().lastStats();
		ImGui::TextDisabled("| Zoom %.0f%% | DC: %u | Quads: %u (Culled: %u)", editorCamera_.zoom() * 100.0f, st.drawCalls, st.emittedQuads, st.culledSprites);

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		if (avail.x > 16.0f && avail.y > 16.0f)
		{
			desiredVpW_ = static_cast<uint32>(avail.x);
			desiredVpH_ = static_cast<uint32>(avail.y);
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
					editorCamera_.setPosition(editorCamera_.position() + Vec2(-delta.x, delta.y) / editorCamera_.zoom());
				}
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					const ImVec2 mp = ImGui::GetIO().MousePos;
					const Vec2 worldClick = editorCamera_.screenToWorld(Vec2(mp.x - imgMin.x, mp.y - imgMin.y));
					const auto &reg = session_.scene().registry();
					Entity picked = INVALID_ENTITY;
					reg.each<Transform2DComponent>([&](Entity ent, const Transform2DComponent &tr) {
						Vec2 halfSize(24.0f, 24.0f);
						if (const auto *spr = reg.tryGet<SpriteComponent>(ent))
							halfSize = spr->size * 0.5f;
						if (std::abs(worldClick.x - tr.position.x) <= halfSize.x && std::abs(worldClick.y - tr.position.y) <= halfSize.y)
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
		if (ImGui::Button("+ Sprite"))
		{
			const Entity e = session_.createEntity("Sprite");
			session_.setComponent(e, "Sprite", nlohmann::json{
			                                       { "size", { 64.0f, 64.0f }            },
                                                   { "tint", { 0.4f, 0.75f, 1.0f, 1.0f } }
            });
			session_.setSelectedEntity(e);
		}
		ImGui::SameLine();
		if (ImGui::Button("+ Light"))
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
		if (ImGui::Button(loc.get("entity.delete").c_str()) && session_.selectedEntity().isValid())
			session_.deleteEntity(session_.selectedEntity());

		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##HierSearch", "Search entities...", hierarchySearchBuf_, sizeof(hierarchySearchBuf_));
		ImGui::Separator();

		const auto &ents = session_.scene().registry().aliveEntities();
		ImGui::TextDisabled("Entities: %zu", ents.size());
		ImGui::BeginChild("HierarchyScroll");
		for (Entity e : ents)
		{
			const auto *tag = session_.scene().registry().tryGet<TagComponent>(e);
			const std::string name = tag ? tag->name : "Entity";
			if (hierarchySearchBuf_[0] != '\0' && name.find(hierarchySearchBuf_) == std::string::npos)
				continue;
			const std::string label = name + "##" + std::to_string(e.raw());
			if (ImGui::Selectable(label.c_str(), session_.selectedEntity() == e))
				session_.setSelectedEntity(e);
		}
		ImGui::EndChild();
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
			ImGui::TextDisabled("Select an entity in Hierarchy or Viewport");
		}
		else
		{
			auto &reg = session_.scene().registry();
			if (auto *tag = reg.tryGet<TagComponent>(sel))
			{
				char nameBuf[128] = {};
				std::snprintf(nameBuf, sizeof(nameBuf), "%s", tag->name.c_str());
				if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf), ImGuiInputTextFlags_EnterReturnsTrue))
					session_.renameEntity(sel, nameBuf);
			}
			if (auto *tr = reg.tryGet<Transform2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Transform2D", ImGuiTreeNodeFlags_DefaultOpen))
				{
					Vec2 pos = tr->position;
					float rot = tr->rotationDeg;
					Vec2 scl = tr->scale;
					if (ImGui::DragFloat2("Position", &pos.x, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
					if (ImGui::DragFloat("Rotation", &rot, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
					if (ImGui::DragFloat2("Scale", &scl.x, 0.05f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              },
                                                                      { "scale",       { scl.x, scl.y } }
                        });
				}
			}
			if (auto *ph = reg.tryGet<PseudoHeightComponent>(sel))
			{
				if (ImGui::CollapsingHeader("PseudoHeight", ImGuiTreeNodeFlags_DefaultOpen))
				{
					float z = ph->zOffset;
					if (ImGui::DragFloat("zOffset", &z, 0.5f, 0.0f, 500.0f))
						session_.setComponent(sel, "PseudoHeight", nlohmann::json{
						                                               { "zOffset", z }
                        });
				}
			}
			if (auto *spr = reg.tryGet<SpriteComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Sprite", ImGuiTreeNodeFlags_DefaultOpen))
				{
					Color tint = spr->tint;
					Vec2 sz = spr->size;
					int layer = spr->layer;
					if (ImGui::ColorEdit4("Tint", &tint.r))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "tint", { tint.r, tint.g, tint.b, tint.a } }
                        });
					if (ImGui::DragFloat2("Size", &sz.x, 1.0f))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "size", { sz.x, sz.y } }
                        });
					if (ImGui::DragInt("Layer", &layer))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "layer", layer }
                        });
				}
			}
			if (auto *light = reg.tryGet<Light2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Light2D", ImGuiTreeNodeFlags_DefaultOpen))
				{
					float intensity = light->intensity;
					float radius = light->radius;
					Color col = light->color;
					if (ImGui::ColorEdit4("Color", &col.r))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "color", { col.r, col.g, col.b, col.a } }
                        });
					if (ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 10.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "intensity", intensity }
                        });
					if (ImGui::DragFloat("Radius", &radius, 2.0f, 8.0f, 2000.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "radius", radius }
                        });
					if (ImGui::SmallButton("Remove Light2D"))
						session_.removeComponent(sel, "Light2D");
				}
			}
			if (auto *txt = reg.tryGet<Text2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Text2D"))
				{
					char textBuf[256] = {};
					std::snprintf(textBuf, sizeof(textBuf), "%s", txt->text.c_str());
					if (ImGui::InputText("Text", textBuf, sizeof(textBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "text", textBuf }
                        });
					float fontSize = txt->fontSize;
					if (ImGui::DragFloat("Font Size", &fontSize, 0.5f, 6.0f, 256.0f))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "fontSize", fontSize }
                        });
					Color col = txt->color;
					if (ImGui::ColorEdit4("Text Color", &col.r))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "color", { col.r, col.g, col.b, col.a } }
                        });
					float outW = txt->outlineWidth;
					if (ImGui::DragFloat("Outline Width", &outW, 0.25f, 0.0f, 16.0f))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "outlineWidth", outW }
                        });
					bool vis = txt->visible;
					if (ImGui::Checkbox("Text Visible", &vis))
						session_.setComponent(sel, "Text2D", nlohmann::json{
						                                         { "visible", vis }
                        });
					if (ImGui::SmallButton("Remove Text2D"))
						session_.removeComponent(sel, "Text2D");
				}
			}
			if (auto *anim = reg.tryGet<AnimatorComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Animator"))
				{
					char clipBuf[128] = {};
					std::snprintf(clipBuf, sizeof(clipBuf), "%s", anim->currentClip.c_str());
					if (ImGui::InputText("Clip", clipBuf, sizeof(clipBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "currentClip", clipBuf }
                        });
					float spd = anim->speed;
					if (ImGui::DragFloat("Speed", &spd, 0.05f, 0.0f, 10.0f))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "speed", spd }
                        });
					bool play = anim->playing;
					if (ImGui::Checkbox("Playing", &play))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "playing", play }
                        });
					bool lp = anim->loop;
					if (ImGui::Checkbox("Loop", &lp))
						session_.setComponent(sel, "Animator", nlohmann::json{
						                                           { "loop", lp }
                        });
					if (ImGui::SmallButton("Remove Animator"))
						session_.removeComponent(sel, "Animator");
				}
			}
			if (auto *cam = reg.tryGet<Camera2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Camera2D"))
				{
					float zoom = cam->zoom;
					if (ImGui::DragFloat("Zoom", &zoom, 0.05f, 0.05f, 20.0f))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "zoom", zoom }
                        });
					bool pri = cam->primary;
					if (ImGui::Checkbox("Primary Camera", &pri))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "primary", pri }
                        });
					bool pp = cam->pixelPerfect;
					if (ImGui::Checkbox("Pixel Perfect", &pp))
						session_.setComponent(sel, "Camera2D", nlohmann::json{
						                                           { "pixelPerfect", pp }
                        });
					if (ImGui::SmallButton("Remove Camera2D"))
						session_.removeComponent(sel, "Camera2D");
				}
			}
			if (auto *rb = reg.tryGet<RigidBody2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("RigidBody2D"))
				{
					const char *bodyTypes[] = { "Static", "Kinematic", "Dynamic" };
					int bt = static_cast<int>(rb->bodyType);
					if (ImGui::Combo("Body Type", &bt, bodyTypes, 3))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "bodyType", bt }
                        });
					bool fr = rb->fixedRotation;
					if (ImGui::Checkbox("Fixed Rotation", &fr))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "fixedRotation", fr }
                        });
					float damp = rb->linearDamping;
					if (ImGui::DragFloat("Linear Damping", &damp, 0.1f, 0.0f, 50.0f))
						session_.setComponent(sel, "RigidBody2D", nlohmann::json{
						                                              { "linearDamping", damp }
                        });
					if (ImGui::SmallButton("Remove RigidBody2D"))
						session_.removeComponent(sel, "RigidBody2D");
				}
			}
			if (auto *col = reg.tryGet<Collider2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Collider2D"))
				{
					const char *shapes[] = { "Box", "Circle", "Polygon" };
					int sh = static_cast<int>(col->shape);
					if (ImGui::Combo("Shape", &sh, shapes, 3))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "shape", sh }
                        });
					Vec2 he = col->halfExtents;
					if (ImGui::DragFloat2("Half Extents", &he.x, 1.0f, 1.0f, 2000.0f))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "halfExtents", { he.x, he.y } }
                        });
					float rad = col->radius;
					if (ImGui::DragFloat("Radius##Col", &rad, 1.0f, 1.0f, 2000.0f))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "radius", rad }
                        });
					bool sens = col->isSensor;
					if (ImGui::Checkbox("Is Sensor", &sens))
						session_.setComponent(sel, "Collider2D", nlohmann::json{
						                                             { "isSensor", sens }
                        });
					if (ImGui::SmallButton("Remove Collider2D"))
						session_.removeComponent(sel, "Collider2D");
				}
			}
			if (auto *em = reg.tryGet<ParticleEmitterComponent>(sel))
			{
				if (ImGui::CollapsingHeader("ParticleEmitter"))
				{
					float rate = em->rate;
					if (ImGui::DragFloat("Emission Rate", &rate, 1.0f, 0.0f, 500.0f))
						session_.setComponent(sel, "ParticleEmitter", nlohmann::json{
						                                                  { "rate", rate }
                        });
					bool play = em->playing;
					if (ImGui::Checkbox("Emitter Playing", &play))
						session_.setComponent(sel, "ParticleEmitter", nlohmann::json{
						                                                  { "playing", play }
                        });
					if (ImGui::SmallButton("Remove ParticleEmitter"))
						session_.removeComponent(sel, "ParticleEmitter");
				}
			}
			if (auto *aud = reg.tryGet<AudioSource2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("AudioSource2D"))
				{
					char pathBuf[256] = {};
					std::snprintf(pathBuf, sizeof(pathBuf), "%s", aud->audio.pathHint.c_str());
					if (ImGui::InputText("Audio Path", pathBuf, sizeof(pathBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "audio", { { "pathHint", pathBuf } } }
                        });
					float vol = aud->volume;
					if (ImGui::DragFloat("Volume", &vol, 0.02f, 0.0f, 2.0f))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "volume", vol }
                        });
					bool pos = aud->playOnStart;
					if (ImGui::Checkbox("Play On Start", &pos))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "playOnStart", pos }
                        });
					bool sp = aud->spatial2D;
					if (ImGui::Checkbox("Spatial 2D", &sp))
						session_.setComponent(sel, "AudioSource2D", nlohmann::json{
						                                                { "spatial2D", sp }
                        });
					if (ImGui::SmallButton("Remove AudioSource2D"))
						session_.removeComponent(sel, "AudioSource2D");
				}
			}
			if (auto *sc = reg.tryGet<ScriptComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Script"))
				{
					char pathBuf[256] = {};
					std::snprintf(pathBuf, sizeof(pathBuf), "%s", sc->script.pathHint.c_str());
					if (ImGui::InputText("Script Path", pathBuf, sizeof(pathBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "Script", nlohmann::json{
						                                         { "script", { { "pathHint", pathBuf } } }
                        });
					bool en = sc->enabled;
					if (ImGui::Checkbox("Script Enabled", &en))
						session_.setComponent(sel, "Script", nlohmann::json{
						                                         { "enabled", en }
                        });
					if (ImGui::SmallButton("Remove Script"))
						session_.removeComponent(sel, "Script");
				}
			}
			if (auto *uie = reg.tryGet<UIElementComponent>(sel))
			{
				if (ImGui::CollapsingHeader("UIElement"))
				{
					char textBuf[256] = {};
					std::snprintf(textBuf, sizeof(textBuf), "%s", uie->text.c_str());
					if (ImGui::InputText("UI Text", textBuf, sizeof(textBuf), ImGuiInputTextFlags_EnterReturnsTrue))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "text", textBuf }
                        });
					float prog = uie->progress;
					if (ImGui::SliderFloat("Progress", &prog, 0.0f, 1.0f))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "progress", prog }
                        });
					bool vis = uie->visible;
					if (ImGui::Checkbox("UI Visible", &vis))
						session_.setComponent(sel, "UIElement", nlohmann::json{
						                                            { "visible", vis }
                        });
					if (ImGui::SmallButton("Remove UIElement"))
						session_.removeComponent(sel, "UIElement");
				}
			}

			ImGui::Separator();
			if (ImGui::Button(loc.get("component.add").c_str(), ImVec2(-1.0f, 0.0f)))
				ImGui::OpenPopup("AddComponentPopup");
			if (ImGui::BeginPopup("AddComponentPopup"))
			{
				const char *compTypes[] = {
					"Sprite", "Animator", "Text2D", "PseudoHeight", "Light2D",
					"ShadowCaster2D", "ShadowOccluder2D", "Camera2D", "Tilemap",
					"Parallax", "ParticleEmitter", "RigidBody2D", "Collider2D",
					"Script", "AudioSource2D", "AudioListener2D", "UICanvas", "UIElement"
				};
				for (const char *ctype : compTypes)
				{
					if (ImGui::MenuItem(ctype))
						session_.setComponent(sel, ctype, nlohmann::json::object());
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
		if (ImGui::Button("Rescan"))
			session_.scanAssets();
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputTextWithHint("##AssetFilter", "Filter assets...", assetSearchBuf_, sizeof(assetSearchBuf_));
		ImGui::Separator();
		ImGui::BeginChild("AssetScroll");
		for (const auto &rec : session_.assetDb().allRecords())
		{
			if (assetSearchBuf_[0] != '\0' && rec.virtualPath.find(assetSearchBuf_) == std::string::npos)
				continue;
			ImGui::Text("[%s] %s", AssetMeta::typeToString(rec.type).c_str(), rec.virtualPath.c_str());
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
		const char *levels[] = { "TRACE", "DEBUG", "INFO", "WARN", "ERROR" };
		ImGui::SetNextItemWidth(90.0f);
		ImGui::Combo("Level", &logFilterLevel_, levels, 5);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f);
		ImGui::InputText("Module", logModuleFilter_, sizeof(logModuleFilter_));
		ImGui::SameLine();
		ImGui::Checkbox("Auto-scroll", &autoScrollConsole_);

		ImGui::Separator();
		ImGui::BeginChild("LogScroll", ImVec2(0, -30), false);
		for (const LogEntry &entry : Log::instance().recentEntries())
		{
			if (static_cast<int>(entry.level) < logFilterLevel_)
				continue;
			if (logModuleFilter_[0] != '\0' && entry.module.find(logModuleFilter_) == std::string::npos)
				continue;

			ImVec4 col(0.84f, 0.87f, 0.92f, 1.0f);
			if (entry.level == LogLevel::WARN)
				col = ImVec4(0.95f, 0.78f, 0.30f, 1.0f);
			else if (entry.level == LogLevel::ERR || entry.level == LogLevel::FATAL)
				col = ImVec4(0.96f, 0.36f, 0.36f, 1.0f);
			else if (entry.level <= LogLevel::DEBUG)
				col = ImVec4(0.56f, 0.60f, 0.68f, 1.0f);

			ImGui::PushStyleColor(ImGuiCol_Text, col);
			ImGui::TextUnformatted(("[" + std::string(Log::levelToString(entry.level)) + "][" + entry.module + "] " + entry.message).c_str());
			ImGui::PopStyleColor();
		}
		if (autoScrollConsole_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
			ImGui::SetScrollHereY(1.0f);
		ImGui::EndChild();

		if (ImGui::InputText("Lua", luaReplBuf_, sizeof(luaReplBuf_), ImGuiInputTextFlags_EnterReturnsTrue))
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
	const std::string title = (loc.language() == Language::ZH_CN) ? "性能分析###Profiler" : "Profiler###Profiler";
	if (ImGui::Begin(title.c_str()))
	{
		const float fps = clock_.fps();
		const float ms = (fps > 0.001f) ? (1000.0f / fps) : 0.0f;
		ImGui::Text("FPS: %.1f (%.2f ms/frame)", fps, ms);
		ImGui::TextDisabled("GPU: %s", rhi_.gpuName().c_str());
		ImGui::Separator();

		const auto &st = pipeline_.renderer().lastStats();
		ImGui::Text("Submitted Sprites : %u", st.submittedSprites);
		ImGui::Text("Frustum Culled    : %u", st.culledSprites);
		ImGui::Text("Emitted Quads     : %u", st.emittedQuads);
		ImGui::Text("Batched Draw Calls: %u", st.drawCalls);
		ImGui::Text("Alive ECS Entities: %zu", session_.scene().registry().aliveCount());
		ImGui::Separator();

		ImGui::PlotLines(
		    "##FrameTime",
		    frameTimeHistory_.data(),
		    static_cast<int>(frameTimeHistory_.size()),
		    static_cast<int>(frameHistoryIdx_),
		    "Frame ms (0-33ms)",
		    0.0f,
		    33.3f,
		    ImVec2(-1.0f, 64.0f));
	}
	ImGui::End();
}

void EditorApp::drawExportModal()
{
	if (showExportModal_)
		ImGui::OpenPopup("ExportGamePopup");

	if (ImGui::BeginPopupModal("ExportGamePopup", &showExportModal_, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::InputText("Output Dir", exportDirBuf_, sizeof(exportDirBuf_));
		ImGui::InputText("Exe Name", exportNameBuf_, sizeof(exportNameBuf_));
		if (ImGui::Button("Export"))
		{
			const ExportResult r = session_.exportGame(exportDirBuf_, exportNameBuf_);
			exportStatus_ = r.success ? ("Exported: " + r.executablePath) : ("Failed: " + r.errorMessage);
		}
		ImGui::SameLine();
		if (ImGui::Button("Close"))
			showExportModal_ = false;
		if (!exportStatus_.empty())
			ImGui::TextWrapped("%s", exportStatus_.c_str());
		ImGui::EndPopup();
	}
}

}
