#include "EditorApp.h"
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/editor/CliRunner.h>
#include <verya/editor/EditorLuaAPI.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/ParallaxLayer.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <nvrhi/utils.h>
#include <algorithm>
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
	}

	if (!openProjDir.empty())
		session_.openProject(openProjDir);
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
		                                            { "size", { 96.0f, 96.0f }           },
                                                    { "tint", { 0.3f, 0.7f, 1.0f, 1.0f } }
        });
		session_.setComponent(sample, "Light2D", nlohmann::json{
		                                             { "type",      0      },
                                                     { "radius",    240.0f },
                                                     { "intensity", 1.5f   }
        });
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
	rhiDesc.enableValidation = true;
	if (!rhi_.initialize(rhiDesc))
		return 1;

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	ImGui::StyleColorsDark();

	// Load CJK font so Simplified Chinese & English render crisply (ImGui 1.92 loads glyphs dynamically)
	const std::string cjkFont = SDFFont::findSystemCJKFontPath();
	if (!cjkFont.empty())
		io.Fonts->AddFontFromFileTTF(cjkFont.c_str(), 18.0f);
	else
		io.Fonts->AddFontDefault();

	ImGui_ImplGlfw_InitForVulkan(window_.nativeHandle(), true);

	{
		renderer_.initialize(rhi_.device(), rhi_.commandList());
		shadowSys_.initialize(rhi_.device());
		lightingPass_.initialize(rhi_.device(), rhi_.commandList());
		postProcessPass_.initialize(rhi_.device(), rhi_.commandList());
		textRenderer_.initialize(rhi_.device());
		imguiBackend_.initialize(rhi_.device(), rhi_.commandList());

		viewportGBuffer_.createMRT(rhi_.device(), 640, 480, nvrhi::Format::RGBA16_FLOAT, nvrhi::Format::RGBA8_UNORM, "Ed_GBuf");
		viewportShadow_.create(rhi_.device(), 640, 480, nvrhi::Format::RGBA8_UNORM, "Ed_Shadow");
		viewportLit_.create(rhi_.device(), 640, 480, nvrhi::Format::RGBA16_FLOAT, "Ed_Lit");
		viewportFinal_.create(rhi_.device(), 640, 480, nvrhi::Format::RGBA8_UNORM, "Ed_Final");

		int frame = 0;
		while (!window_.shouldClose())
		{
			window_.pollEvents();
			const float dt = clock_.tick();

			if (window_.consumeResizedFlag() && !window_.isMinimized())
				rhi_.resizeSwapchain(window_.framebufferWidth(), window_.framebufferHeight());

			if (session_.playState() == PlayState::PLAYING)
				session_.stepSimulation(dt);

			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();
			ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());

			drawMenuBar();
			drawViewportPanel();
			drawHierarchyPanel();
			drawInspectorPanel();
			drawAssetBrowserPanel();
			drawConsolePanel();
			drawExportModal();

			ImGui::Render();

			if (!window_.isMinimized() && rhi_.beginFrame())
			{
				auto *cmd = rhi_.commandList();
				cmd->open();

				// 1. Render Scene into offscreen Viewport RenderTarget2D
				renderer_.beginScene(editorCamera_);
				ParallaxSystem::submit(session_.scene(), editorCamera_, renderer_);
				renderer_.submitScene(session_.scene());
				session_.particles().submit(session_.scene(), renderer_);
				DebugDraw2D::submitSceneDebug(session_.scene(), editorCamera_, session_.debugDrawFlags(), renderer_);
				renderer_.flush(cmd, viewportGBuffer_.framebuffer(), true, Color(0.08f, 0.10f, 0.13f, 1.0f), true);

				shadowSys_.renderOccluderMask(cmd, session_.scene(), editorCamera_, viewportShadow_);
				lightingPass_.render(cmd, session_.scene(), editorCamera_, viewportGBuffer_.colorTexture(), viewportGBuffer_.secondaryTexture(), viewportShadow_.colorTexture(), viewportLit_.framebuffer());
				postProcessPass_.render(cmd, session_.scene().postProcess(), viewportLit_.colorTexture(), viewportFinal_.framebuffer(), static_cast<float>(clock_.elapsedTime()));

				// 2. Render ImGui docking UI to Swapchain
				nvrhi::utils::ClearColorAttachment(cmd, rhi_.currentBackbufferFramebuffer(), 0, nvrhi::Color(0.06f, 0.07f, 0.09f, 1.0f));
				imguiBackend_.renderDrawData(ImGui::GetDrawData(), cmd, rhi_.currentBackbufferFramebuffer());

				cmd->close();
				rhi_.device()->executeCommandList(cmd);
				rhi_.endFrame();
			}

			++frame;
			if (smokeFrames >= 0 && frame >= smokeFrames)
				break;
		}

		rhi_.waitIdle();
		viewportFinal_ = RenderTarget2D();
		viewportLit_ = RenderTarget2D();
		viewportShadow_ = RenderTarget2D();
		viewportGBuffer_ = RenderTarget2D();
		imguiBackend_.shutdown();
		textRenderer_.shutdown();
		postProcessPass_.shutdown();
		lightingPass_.shutdown();
		shadowSys_.shutdown();
		renderer_.shutdown();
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
			if (ImGui::Button(loc.get("action.play").c_str()))
				session_.play();
		}
		else
		{
			if (ImGui::Button(loc.get("action.pause").c_str()))
				session_.pause();
		}
		if (ImGui::Button(loc.get("action.stop").c_str()))
			session_.stop();
		if (ImGui::Button(loc.get("action.step").c_str()))
			session_.stepSimulation(1.0f / 60.0f);

		ImGui::EndMainMenuBar();
	}
}

void EditorApp::drawViewportPanel()
{
	auto &loc = Localization::instance();
	if (ImGui::Begin(loc.get("panel.viewport").c_str()))
	{
		ImGui::Checkbox("Colliders", &session_.debugDrawFlags().colliders);
		ImGui::SameLine();
		ImGui::Checkbox("Lights", &session_.debugDrawFlags().lights);
		ImGui::SameLine();
		ImGui::Checkbox("Occluders", &session_.debugDrawFlags().occluders);
		ImGui::SameLine();
		ImGui::Text("FPS: %.1f | DrawCalls: %u", clock_.fps(), renderer_.lastStats().drawCalls);

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		if (avail.x > 4.0f && avail.y > 4.0f && viewportFinal_.colorTexture())
		{
			ImGui::Image(reinterpret_cast<ImTextureID>(viewportFinal_.colorTexture()), avail);
			if (ImGui::IsItemHovered())
			{
				const float wheel = ImGui::GetIO().MouseWheel;
				if (wheel != 0.0f)
					editorCamera_.setZoom(std::clamp(editorCamera_.zoom() * (1.0f + wheel * 0.1f), 0.1f, 10.0f));
				if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
				{
					const ImVec2 delta = ImGui::GetIO().MouseDelta;
					editorCamera_.setPosition(editorCamera_.position() + Vec2(-delta.x, delta.y) / editorCamera_.zoom());
				}
			}
		}
	}
	ImGui::End();
}

void EditorApp::drawHierarchyPanel()
{
	auto &loc = Localization::instance();
	if (ImGui::Begin(loc.get("panel.hierarchy").c_str()))
	{
		if (ImGui::Button(loc.get("entity.create").c_str()))
			session_.createEntity("NewEntity");
		ImGui::SameLine();
		if (ImGui::Button(loc.get("entity.delete").c_str()) && session_.selectedEntity().isValid())
			session_.deleteEntity(session_.selectedEntity());

		ImGui::Separator();
		for (Entity e : session_.scene().registry().aliveEntities())
		{
			const auto *tag = session_.scene().registry().tryGet<TagComponent>(e);
			const std::string label = (tag ? tag->name : "Entity") + "##" + std::to_string(e.raw());
			if (ImGui::Selectable(label.c_str(), session_.selectedEntity() == e))
				session_.setSelectedEntity(e);
		}
	}
	ImGui::End();
}

void EditorApp::drawInspectorPanel()
{
	auto &loc = Localization::instance();
	if (ImGui::Begin(loc.get("panel.inspector").c_str()))
	{
		const Entity sel = session_.selectedEntity();
		if (!sel.isValid() || !session_.scene().registry().isAlive(sel))
		{
			ImGui::TextDisabled("No entity selected");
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
					if (ImGui::DragFloat2("Position", &pos.x, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              }
                        });
					if (ImGui::DragFloat("Rotation", &rot, 1.0f))
						session_.setComponent(sel, "Transform2D", nlohmann::json{
						                                              { "position",    { pos.x, pos.y } },
                                                                      { "rotationDeg", rot              }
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
					if (ImGui::ColorEdit4("Tint", &tint.r))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "tint", { tint.r, tint.g, tint.b, tint.a } }
                        });
					if (ImGui::DragFloat2("Size", &sz.x, 1.0f))
						session_.setComponent(sel, "Sprite", nlohmann::json{
						                                         { "size", { sz.x, sz.y } }
                        });
				}
			}
			if (auto *light = reg.tryGet<Light2DComponent>(sel))
			{
				if (ImGui::CollapsingHeader("Light2D", ImGuiTreeNodeFlags_DefaultOpen))
				{
					float intensity = light->intensity;
					float radius = light->radius;
					if (ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, 10.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "intensity", intensity }
                        });
					if (ImGui::DragFloat("Radius", &radius, 2.0f, 8.0f, 2000.0f))
						session_.setComponent(sel, "Light2D", nlohmann::json{
						                                          { "radius", radius }
                        });
				}
			}
		}
	}
	ImGui::End();
}

void EditorApp::drawAssetBrowserPanel()
{
	auto &loc = Localization::instance();
	if (ImGui::Begin(loc.get("panel.assets").c_str()))
	{
		if (ImGui::Button("Rescan"))
			session_.scanAssets();
		ImGui::Separator();
		for (const auto &rec : session_.assetDb().allRecords())
			ImGui::Text("[%s] %s", AssetMeta::typeToString(rec.type).c_str(), rec.virtualPath.c_str());
	}
	ImGui::End();
}

void EditorApp::drawConsolePanel()
{
	auto &loc = Localization::instance();
	if (ImGui::Begin(loc.get("panel.console").c_str()))
	{
		const char *levels[] = { "TRACE", "DEBUG", "INFO", "WARN", "ERROR" };
		ImGui::SetNextItemWidth(100.0f);
		ImGui::Combo("Level", &logFilterLevel_, levels, 5);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(140.0f);
		ImGui::InputText("Module", logModuleFilter_, sizeof(logModuleFilter_));

		ImGui::Separator();
		ImGui::BeginChild("LogScroll", ImVec2(0, -30), false);
		for (const LogEntry &entry : Log::instance().recentEntries())
		{
			if (static_cast<int>(entry.level) < logFilterLevel_)
				continue;
			if (logModuleFilter_[0] != '\0' && entry.module.find(logModuleFilter_) == std::string::npos)
				continue;
			ImGui::Text("[%s][%s] %s", Log::levelToString(entry.level), entry.module.c_str(), entry.message.c_str());
		}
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
