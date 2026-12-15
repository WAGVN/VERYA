#include <verya/assets/AssetDatabase.h>
#include <verya/assets/PakArchive.h>
#include <verya/assets/VFS.h>
#include <verya/audio/AudioEngine.h>
#include <verya/core/CrashHandler.h>
#include <verya/core/Localization.h>
#include <verya/core/Log.h>
#include <verya/core/Time.h>
#include <verya/ecs/Scene.h>
#include <verya/ecs/SceneSerializer.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/ChunkStreamer.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/ParticleSystem.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/graphics/TilemapLoader.h>
#include <verya/physics/PhysicsWorld2D.h>
#include <verya/platform/Input.h>
#include <verya/platform/Paths.h>
#include <verya/platform/Window.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/ui/UISystem.h>

#include <nlohmann/json.hpp>
#include <nvrhi/utils.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>

int main(int argc, char **argv)
{
	const std::vector<std::string> args = verya::Paths::commandLineArgsUtf8(argc, argv);

	int maxSmokeFrames = -1;
	std::string screenshotPath;
	std::string projectDirOverride;
	bool noVsync = false;
	bool forceValidation = false;

	for (size_t i = 1; i < args.size(); ++i)
	{
		const std::string &arg = args[i];
		if (arg == "--smoke-frames" && i + 1 < args.size())
			maxSmokeFrames = std::stoi(args[++i]);
		else if (arg == "--screenshot" && i + 1 < args.size())
			screenshotPath = args[++i];
		else if (arg == "--project" && i + 1 < args.size())
			projectDirOverride = args[++i];
		else if (arg == "--no-vsync")
			noVsync = true;
		else if (arg == "--validation")
			forceValidation = true;
	}

	const std::filesystem::path exeDir = verya::Paths::executableDir();
	const std::filesystem::path cfgPath = projectDirOverride.empty()
	    ? (exeDir / L"verya_game.json")
	    : (verya::Paths::fromUtf8(projectDirOverride) / L"project.vproj");

	std::string gameTitle = "Verya Runtime";
	std::string startScenePath = "scenes/main.vscene";
	std::string pakFile = "game.vpak";
	std::string fontAssetPath;

	std::error_code ec;
	const bool cfgExists = std::filesystem::exists(cfgPath, ec);
	if (cfgExists)
	{
		try
		{
			std::ifstream in(cfgPath, std::ios::in | std::ios::binary);
			if (!in.is_open())
			{
				VERYA_LOG_FATAL("Runtime", "Failed to open game configuration: ", verya::Paths::toUtf8(cfgPath));
				return 1;
			}
			nlohmann::json cfg;
			in >> cfg;
			if (!cfg.is_object())
			{
				VERYA_LOG_FATAL("Runtime", "Invalid game configuration (root must be JSON object): ", verya::Paths::toUtf8(cfgPath));
				return 1;
			}
			gameTitle = cfg.value("name", gameTitle);
			startScenePath = cfg.value("startScene", startScenePath);
			pakFile = cfg.value("pakFile", pakFile);
			fontAssetPath = cfg.value("fontPath", fontAssetPath);
		}
		catch (const std::exception &ex)
		{
			VERYA_LOG_FATAL("Runtime", "Failed to parse game configuration '", verya::Paths::toUtf8(cfgPath), "': ", ex.what());
			return 1;
		}
	}

	const std::filesystem::path logDirectory = verya::Paths::logsDir(gameTitle);
	verya::Paths::pruneOldLogs(logDirectory, 10);
	const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
	                       std::chrono::system_clock::now().time_since_epoch())
	                       .count();
	const std::filesystem::path sessionLogPath = logDirectory / ("runtime_" + std::to_string(nowMs) + ".log");
	verya::Log::instance().setLogFile(verya::Paths::toUtf8(sessionLogPath));
	verya::CrashHandler::install(verya::Paths::toUtf8(logDirectory));

	verya::VFS vfs;
	verya::AssetDatabase assetDb;
	bool hasProject = false;
	std::string mountLabel = "<empty>";

	if (!projectDirOverride.empty())
	{
		const std::filesystem::path projPath = verya::Paths::fromUtf8(projectDirOverride);
		if (!std::filesystem::exists(projPath, ec))
		{
			VERYA_LOG_FATAL("Runtime", "Project directory does not exist: ", projectDirOverride);
			return 1;
		}
		vfs.mount(std::make_unique<verya::DirectoryMount>(projectDirOverride));
		assetDb.scanDirectory(projectDirOverride);
		hasProject = true;
		mountLabel = projectDirOverride;
	}
	else if (cfgExists || std::filesystem::exists(exeDir / verya::Paths::fromUtf8(pakFile), ec))
	{
		const std::filesystem::path pakPath = exeDir / verya::Paths::fromUtf8(pakFile);
		if (!std::filesystem::exists(pakPath, ec))
		{
			VERYA_LOG_FATAL("Runtime", "Missing required game archive: ", verya::Paths::toUtf8(pakPath));
			return 1;
		}
		auto pakMount = std::make_unique<verya::ArchiveMount>();
		if (!pakMount->open(verya::Paths::toUtf8(pakPath)))
		{
			VERYA_LOG_FATAL("Runtime", "Failed to open game archive: ", verya::Paths::toUtf8(pakPath));
			return 1;
		}
		vfs.mount(std::move(pakMount));
		assetDb.indexFromVFS(vfs);
		hasProject = true;
		mountLabel = verya::Paths::toUtf8(pakPath);
	}
	else
	{
		VERYA_LOG_WARN("Runtime", "No project or verya_game.json found alongside ", verya::Paths::toUtf8(exeDir), "; launching empty smoke scene");
	}

	verya::Window window;
	verya::WindowDesc winDesc;
	winDesc.title = gameTitle;
	winDesc.visible = (maxSmokeFrames < 0);
	if (!window.create(winDesc))
	{
		VERYA_LOG_FATAL("Runtime", "Failed to create application window");
		return 1;
	}

	verya::Input input;
	input.attachToWindow(window.nativeHandle());

	verya::VulkanContext rhi;
	verya::VulkanContextDesc rhiDesc;
	rhiDesc.appName = gameTitle;
	rhiDesc.window = &window;
	rhiDesc.vsync = !noVsync;
	if (forceValidation)
		rhiDesc.enableValidation = true;
	if (!rhi.initialize(rhiDesc))
	{
		VERYA_LOG_FATAL("Runtime", "Failed to initialize Vulkan/NVRHI graphics context");
		window.destroy();
		return 1;
	}

	VERYA_LOG_INFO("Runtime",
	               "Verya Engine v0.2.0 | GPU: ", rhi.gpuName(),
	               " | ExeDir: ", verya::Paths::toUtf8(exeDir),
	               " | Content: ", mountLabel,
	               " | StartScene: ", startScenePath);

	int exitCode = 0;
	{
		verya::Renderer2D renderer;
		verya::Shadow2DSystem shadowSys;
		verya::Lighting2DPass lightingPass;
		verya::PostProcessPass postProcessPass;
		verya::TextRenderer textRenderer;

		if (!renderer.initialize(rhi.device(), rhi.commandList()) ||
		    !shadowSys.initialize(rhi.device()) ||
		    !lightingPass.initialize(rhi.device(), rhi.commandList()) ||
		    !postProcessPass.initialize(rhi.device(), rhi.commandList()) ||
		    !textRenderer.initialize(rhi.device()))
		{
			VERYA_LOG_FATAL("Runtime", "Failed to initialize one or more 2D rendering subsystems");
			textRenderer.shutdown();
			postProcessPass.shutdown();
			lightingPass.shutdown();
			shadowSys.shutdown();
			renderer.shutdown();
			rhi.shutdown();
			window.destroy();
			return 1;
		}

		verya::SDFFont defaultFont;
		bool fontLoaded = false;
		if (hasProject)
		{
			std::vector<std::string> fontCandidates;
			if (!fontAssetPath.empty())
				fontCandidates.push_back(fontAssetPath);
			fontCandidates.push_back("assets/fonts/default.ttf");
			fontCandidates.push_back("assets/fonts/default.otf");
			for (const std::string &fp : fontCandidates)
			{
				std::vector<verya::uint8> fontBytes;
				if (vfs.readBytes(fp, fontBytes) && defaultFont.loadFromMemory(fontBytes, 28.0f, 1024))
				{
					fontLoaded = true;
					VERYA_LOG_INFO("Runtime", "Loaded packaged font from VFS: ", fp);
					break;
				}
			}
		}
		if (!fontLoaded)
		{
			if (!defaultFont.loadFromFile("", 28.0f, 1024))
				VERYA_LOG_WARN("Runtime", "No packaged or system SDF font available; UI text rendering will be skipped");
		}

		nvrhi::CommandListHandle uploadCmd = rhi.device()->createCommandList();
		if (!uploadCmd)
		{
			VERYA_LOG_FATAL("Runtime", "Failed to create texture upload command list");
			exitCode = 1;
		}

		verya::Texture2D ellipseShadowTex;
		if (exitCode == 0)
		{
			const int S = 32;
			std::vector<verya::uint8> px(S * S * 4, 255);
			for (int y = 0; y < S; ++y)
			{
				for (int x = 0; x < S; ++x)
				{
					const float dx = (x + 0.5f - S * 0.5f) / (S * 0.5f);
					const float dy = (y + 0.5f - S * 0.5f) / (S * 0.5f);
					const float d = std::sqrt(dx * dx + dy * dy);
					const float a = std::clamp(1.0f - d * d, 0.0f, 1.0f);
					px[(y * S + x) * 4 + 3] = static_cast<verya::uint8>(a * 255.0f);
				}
			}
			ellipseShadowTex.createFromRGBA8(rhi.device(), uploadCmd.Get(), S, S, px.data(), verya::TextureFilter::LINEAR, "EllipseShadow");
		}

		std::unordered_map<std::string, std::unique_ptr<verya::Texture2D>> textureCache;
		std::unordered_map<verya::UUID, verya::Texture2D *> uuidTexCache;
		std::unordered_map<std::string, verya::Texture2D *> hintTexCache;

		auto loadByVirtualPath = [&](const std::string &vpath) -> verya::Texture2D * {
			if (vpath.empty())
				return nullptr;
			auto it = textureCache.find(vpath);
			if (it != textureCache.end())
				return it->second.get();
			std::vector<verya::uint8> bytes;
			if (!vfs.readBytes(vpath, bytes))
			{
				textureCache[vpath] = nullptr;
				return nullptr;
			}
			auto tex = std::make_unique<verya::Texture2D>();
			if (!tex->loadFromMemory(rhi.device(), uploadCmd.Get(), bytes.data(), bytes.size(), verya::TextureFilter::NEAREST, vpath))
			{
				textureCache[vpath] = nullptr;
				return nullptr;
			}
			auto *raw = tex.get();
			textureCache[vpath] = std::move(tex);
			return raw;
		};

		auto resolveTex = [&](const verya::AssetRef &albedoRef, const verya::AssetRef &normalRef) -> verya::ResolvedSpriteTextures {
			verya::ResolvedSpriteTextures out;
			auto fetch = [&](const verya::AssetRef &ref) -> verya::Texture2D * {
				if (ref.uuid.isValid())
				{
					auto uit = uuidTexCache.find(ref.uuid);
					if (uit != uuidTexCache.end())
						return uit->second;
					const std::string resolved = assetDb.resolvePath(ref);
					verya::Texture2D *tex = loadByVirtualPath(resolved);
					uuidTexCache[ref.uuid] = tex;
					return tex;
				}
				if (!ref.pathHint.empty())
				{
					auto hit = hintTexCache.find(ref.pathHint);
					if (hit != hintTexCache.end())
						return hit->second;
					const std::string resolved = assetDb.resolvePath(ref);
					verya::Texture2D *tex = loadByVirtualPath(resolved);
					hintTexCache[ref.pathHint] = tex;
					return tex;
				}
				return nullptr;
			};

			if (auto *a = fetch(albedoRef))
			{
				out.albedo = a->handle();
				out.sampler = a->sampler();
				out.pixelSize = verya::Vec2(static_cast<float>(a->width()), static_cast<float>(a->height()));
			}
			if (auto *n = fetch(normalRef))
				out.normal = n->handle();
			return out;
		};

		struct CachedTilemap
		{
			std::string resolvedPath;
			verya::TilemapData data;
			verya::ChunkStreamer streamer;
		};
		std::unordered_map<verya::uint64, CachedTilemap> tilemapCache;
		auto submitTilemaps = [&](const verya::Scene &activeScene, const verya::Camera2D &cam) {
			const auto &reg = activeScene.registry();
			const verya::Rectf camBounds = cam.worldBounds();
			reg.each<verya::TilemapComponent>([&](verya::Entity ent, const verya::TilemapComponent &tm) {
				if (!tm.visible)
					return;
				const std::string vpath = assetDb.resolvePath(tm.tilemap);
				if (vpath.empty())
					return;

				CachedTilemap &entry = tilemapCache[ent.raw()];
				if (entry.resolvedPath != vpath)
				{
					entry.resolvedPath = vpath;
					entry.data = verya::TilemapData{};
					entry.streamer.clear();
					entry.streamer.setChunkSize(tm.chunkSize);
					std::string text;
					if (vfs.readString(vpath, text))
					{
						const std::string baseDir = std::filesystem::path(vpath).parent_path().generic_string();
						const bool isTmx = (vpath.size() >= 4 && vpath.compare(vpath.size() - 4, 4, ".tmx") == 0);
						const bool loaded = isTmx
						    ? verya::TilemapLoader::loadFromTmxString(text, entry.data, baseDir)
						    : verya::TilemapLoader::loadFromJsonString(text, entry.data, baseDir);
						if (loaded)
							entry.streamer.setMap(&entry.data);
					}
				}

				if (entry.data.width <= 0 || entry.data.height <= 0)
					return;

				const auto *tr = reg.tryGet<verya::Transform2DComponent>(ent);
				const verya::Vec2 mapOffset = tr ? tr->position : verya::Vec2(0.0f);
				const verya::Rectf localBounds(camBounds.x - mapOffset.x, camBounds.y - mapOffset.y, camBounds.w, camBounds.h);
				entry.streamer.update(localBounds, tm.activeRadiusChunks, tm.sortLayer, [&](const verya::TilesetInfo &ts) -> verya::ResolvedSpriteTextures {
					verya::ResolvedSpriteTextures res;
					if (verya::Texture2D *t = loadByVirtualPath(verya::VFS::normalizePath(ts.imagePath)))
					{
						res.albedo = t->handle();
						res.sampler = t->sampler();
						res.pixelSize = verya::Vec2(static_cast<float>(t->width()), static_cast<float>(t->height()));
					}
					return res;
				});
				entry.streamer.submit(renderer, mapOffset);
			});
		};

		verya::Scene scene("MainScene");
		if (exitCode == 0 && hasProject)
		{
			std::string sceneJson;
			if (!vfs.readString(startScenePath, sceneJson))
			{
				VERYA_LOG_FATAL("Runtime", "Missing start scene in VFS: ", startScenePath);
				exitCode = 1;
			}
			else if (!verya::SceneSerializer::deserializeFromString(scene, sceneJson))
			{
				VERYA_LOG_FATAL("Runtime", "Failed to parse start scene JSON: ", startScenePath);
				exitCode = 1;
			}
		}

		verya::PhysicsWorld2D physics;
		verya::ParticleSystem particles;
		verya::AudioEngine audio;
		if (!audio.initialize(&vfs))
			VERYA_LOG_WARN("Runtime", "Audio device unavailable; continuing with null/silent audio mode");
		verya::UISystem ui;
		verya::AnimationLibrary animLib;
		verya::Time clock;
		verya::LuaEngine lua;

		if (exitCode == 0)
		{
			if (!lua.initialize())
			{
				VERYA_LOG_FATAL("Runtime", "Failed to initialize Lua scripting engine");
				exitCode = 1;
			}
			else
			{
				lua.bindSubsystems(&scene, &vfs, &assetDb, &input, &physics, &audio, &particles, &clock);
				physics.setContactCallback([&](const verya::PhysicsContactEvent &ev) {
					if (scene.registry().isAlive(ev.entityA))
						lua.dispatchCollision(ev.entityA, ev.entityB, ev.isSensor, ev.began);
					if (scene.registry().isAlive(ev.entityB))
						lua.dispatchCollision(ev.entityB, ev.entityA, ev.isSensor, ev.began);
				});
				lua.startSceneScripts();
			}
		}

		verya::RenderTarget2D gbufferRT;
		verya::RenderTarget2D shadowMaskRT;
		verya::RenderTarget2D litRT;
		verya::RenderTarget2D finalRT;

		auto ensureRenderTargets = [&](verya::uint32 w, verya::uint32 h) {
			if (w == 0 || h == 0)
				return;
			if (gbufferRT.width() == w && gbufferRT.height() == h)
				return;
			gbufferRT.createMRT(rhi.device(), w, h, nvrhi::Format::RGBA16_FLOAT, nvrhi::Format::RGBA8_UNORM, "Runtime_GBuffer");
			shadowMaskRT.create(rhi.device(), w, h, nvrhi::Format::RGBA8_UNORM, "Runtime_ShadowMask");
			litRT.create(rhi.device(), w, h, nvrhi::Format::RGBA16_FLOAT, "Runtime_Lit");
			finalRT.create(rhi.device(), w, h, rhi.swapchainFormat(), "Runtime_Final");
		};

		verya::FixedStepRunner fixedRunner(1.0f / 60.0f, 5);
		int frame = 0;

		while (exitCode == 0 && !window.shouldClose())
		{
			window.pollEvents();
			input.beginFrame();
			const float dt = clock.tick();

			if (window.consumeResizedFlag() && !window.isMinimized())
				rhi.resizeSwapchain(window.framebufferWidth(), window.framebufferHeight());

			fixedRunner.advance(dt, [&](float fixedDt) {
				physics.step(scene, fixedDt);
				lua.fixedUpdate(fixedDt);
			});

			verya::PseudoHeightSystem::update(scene, dt);
			verya::ParallaxSystem::update(scene, dt);
			verya::AnimationSystem::update(scene, animLib, dt, [&](verya::Entity ent, const verya::AnimationEvent &ev) {
				lua.dispatchAnimationEvent(ent, ev.eventName, ev.payload);
			});
			particles.update(scene, dt);
			ui.update(scene, input, static_cast<verya::uint32>(window.framebufferWidth()), static_cast<verya::uint32>(window.framebufferHeight()), [&](const verya::UIEvent &ev) {
				lua.dispatchUIEvent(ev);
			});
			lua.update(dt);
			audio.update(&scene, dt);

			if (!window.isMinimized() && rhi.beginFrame())
			{
				const verya::uint32 sw = rhi.swapchainWidth();
				const verya::uint32 sh = rhi.swapchainHeight();
				ensureRenderTargets(sw, sh);

				verya::Camera2D cam(sw, sh);
				const verya::Entity camEnt = scene.findPrimaryCamera();
				if (camEnt.isValid())
				{
					cam = verya::Camera2D::fromComponents(
					    scene.registry().get<verya::Transform2DComponent>(camEnt),
					    scene.registry().get<verya::Camera2DComponent>(camEnt));
					cam.setViewportSize(sw, sh);
				}

				auto *cmd = rhi.commandList();
				cmd->open();

				renderer.beginScene(cam);
				verya::ParallaxSystem::submit(scene, cam, renderer, resolveTex);
				submitTilemaps(scene, cam);
				verya::Shadow2DSystem::submitGroundShadows(scene, renderer, ellipseShadowTex, resolveTex);
				renderer.submitScene(scene, resolveTex);
				particles.submit(scene, renderer, resolveTex);
				renderer.flush(cmd, gbufferRT.framebuffer(), true, verya::Color(0.08f, 0.10f, 0.14f, 1.0f), true);

				shadowSys.renderOccluderMask(cmd, scene, cam, shadowMaskRT);
				lightingPass.render(cmd, scene, cam, gbufferRT.colorTexture(), gbufferRT.secondaryTexture(), shadowMaskRT.colorTexture(), litRT.framebuffer());

				verya::Vec2 shakeOff;
				float shakeAng = 0.0f;
				verya::PostProcessPass::updateShake(scene.postProcess(), dt, static_cast<float>(clock.elapsedTime()), shakeOff, shakeAng);
				postProcessPass.render(cmd, scene.postProcess(), litRT.colorTexture(), finalRT.framebuffer(), static_cast<float>(clock.elapsedTime()), shakeOff, shakeAng);

				ui.render(rhi.device(), cmd, finalRT.framebuffer(), scene, renderer, textRenderer, &defaultFont, sw, sh, resolveTex);

				// Blit finalRT to swapchain backbuffer
				cmd->copyTexture(rhi.currentBackbuffer(), nvrhi::TextureSlice(), finalRT.colorTexture(), nvrhi::TextureSlice());

				cmd->close();
				rhi.device()->executeCommandList(cmd);
				rhi.endFrame();

				if (!screenshotPath.empty() && ((maxSmokeFrames > 0 && frame == maxSmokeFrames - 1) || (maxSmokeFrames < 0 && frame == 1)))
				{
					verya::Renderer2D::saveRenderTargetPNG(rhi.device(), cmd, finalRT, screenshotPath);
				}
			}

			++frame;
			if (maxSmokeFrames >= 0 && frame >= maxSmokeFrames)
				break;
		}

		rhi.waitIdle();
		physics.setContactCallback(nullptr);
		lua.shutdown();
		audio.shutdown();
		tilemapCache.clear();
		uuidTexCache.clear();
		hintTexCache.clear();
		textureCache.clear();
		ellipseShadowTex = verya::Texture2D();
		uploadCmd = nullptr;
		textRenderer.shutdown();
		postProcessPass.shutdown();
		lightingPass.shutdown();
		shadowSys.shutdown();
		renderer.shutdown();
	}

	rhi.shutdown();
	window.destroy();
	return exitCode;
}
