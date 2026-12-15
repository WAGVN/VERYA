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
#include <verya/platform/Window.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <verya/scripting/LuaEngine.h>
#include <verya/ui/UISystem.h>

#include <nlohmann/json.hpp>
#include <nvrhi/utils.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>

namespace {

std::filesystem::path findExecutableDir(const char *argv0)
{
	if (argv0 && *argv0)
		return std::filesystem::absolute(argv0).parent_path();
	return std::filesystem::current_path();
}

}

int main(int argc, char **argv)
{
	verya::CrashHandler::install("logs");

	int maxSmokeFrames = -1;
	std::string screenshotPath;
	std::string projectDirOverride;
	bool noVsync = false;
	bool forceValidation = false;

	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--smoke-frames" && i + 1 < argc)
			maxSmokeFrames = std::stoi(argv[++i]);
		else if (arg == "--screenshot" && i + 1 < argc)
			screenshotPath = argv[++i];
		else if (arg == "--project" && i + 1 < argc)
			projectDirOverride = argv[++i];
		else if (arg == "--no-vsync")
			noVsync = true;
		else if (arg == "--validation")
			forceValidation = true;
	}

	const std::filesystem::path exeDir = findExecutableDir(argc > 0 ? argv[0] : "");
	const std::filesystem::path cfgPath = projectDirOverride.empty()
	    ? (exeDir / "verya_game.json")
	    : (std::filesystem::path(projectDirOverride) / "project.vproj");

	std::string gameTitle = "Verya Runtime";
	std::string startScenePath = "scenes/main.vscene";
	std::string pakFile = "game.vpak";

	verya::VFS vfs;
	verya::AssetDatabase assetDb;
	bool hasProject = false;

	if (std::filesystem::exists(cfgPath))
	{
		try
		{
			std::ifstream in(cfgPath);
			nlohmann::json cfg;
			in >> cfg;
			gameTitle = cfg.value("name", gameTitle);
			startScenePath = cfg.value("startScene", startScenePath);
			pakFile = cfg.value("pakFile", pakFile);
		}
		catch (...)
		{
		}
	}

	if (!projectDirOverride.empty() && std::filesystem::exists(projectDirOverride))
	{
		vfs.mount(std::make_unique<verya::DirectoryMount>(projectDirOverride));
		assetDb.scanDirectory(projectDirOverride);
		hasProject = true;
	}
	else if (std::filesystem::exists(exeDir / pakFile))
	{
		auto pakMount = std::make_unique<verya::ArchiveMount>();
		if (pakMount->open((exeDir / pakFile).string()))
		{
			vfs.mount(std::move(pakMount));
			assetDb.indexFromVFS(vfs);
			hasProject = true;
		}
	}

	verya::Window window;
	verya::WindowDesc winDesc;
	winDesc.title = gameTitle;
	winDesc.visible = (maxSmokeFrames < 0);
	if (!window.create(winDesc))
		return 1;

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
		return 1;

	{
		verya::Renderer2D renderer;
		verya::Shadow2DSystem shadowSys;
		verya::Lighting2DPass lightingPass;
		verya::PostProcessPass postProcessPass;
		verya::TextRenderer textRenderer;
		renderer.initialize(rhi.device(), rhi.commandList());
		shadowSys.initialize(rhi.device());
		lightingPass.initialize(rhi.device(), rhi.commandList());
		postProcessPass.initialize(rhi.device(), rhi.commandList());
		textRenderer.initialize(rhi.device());

		verya::SDFFont defaultFont;
		defaultFont.loadFromFile("", 28.0f, 1024);

		nvrhi::CommandListHandle uploadCmd = rhi.device()->createCommandList();

		verya::Texture2D ellipseShadowTex;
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
		if (hasProject)
		{
			std::string sceneJson;
			if (vfs.readString(startScenePath, sceneJson))
				verya::SceneSerializer::deserializeFromString(scene, sceneJson);
		}

		verya::PhysicsWorld2D physics;
		verya::ParticleSystem particles;
		verya::AudioEngine audio;
		audio.initialize(&vfs);
		verya::UISystem ui;
		verya::AnimationLibrary animLib;
		verya::Time clock;
		verya::LuaEngine lua;
		lua.initialize();
		lua.bindSubsystems(&scene, &vfs, &assetDb, &input, &physics, &audio, &particles, &clock);
		lua.startSceneScripts();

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

		float fixedAccum = 0.0f;
		constexpr float FIXED_DT = 1.0f / 60.0f;
		int frame = 0;

		while (!window.shouldClose())
		{
			window.pollEvents();
			input.beginFrame();
			const float dt = clock.tick();

			if (window.consumeResizedFlag() && !window.isMinimized())
				rhi.resizeSwapchain(window.framebufferWidth(), window.framebufferHeight());

			fixedAccum += dt;
			while (fixedAccum >= FIXED_DT)
			{
				physics.step(scene, FIXED_DT);
				lua.fixedUpdate(FIXED_DT);
				fixedAccum -= FIXED_DT;
			}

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
	return 0;
}
