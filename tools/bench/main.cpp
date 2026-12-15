#include <verya/core/Log.h>
#include <verya/core/Time.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/RenderPipeline2D.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/SpriteBatch.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/Texture2D.h>
#include <verya/rhi/VulkanContext.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

struct BenchResult
{
	std::string name;
	int frames = 0;
	double avgMs = 0.0;
	double p50Ms = 0.0;
	double p95Ms = 0.0;
	double p99Ms = 0.0;
	double fps = 0.0;
	verya::uint32 drawCalls = 0;
	verya::uint32 submittedSprites = 0;
	verya::uint32 culledSprites = 0;
};

double nowMs()
{
	return static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()) / 1e6;
}

double percentile(const std::vector<double> &sorted, double p)
{
	if (sorted.empty())
		return 0.0;
	const size_t idx = std::min(sorted.size() - 1, static_cast<size_t>(p * static_cast<double>(sorted.size() - 1)));
	return sorted[idx];
}

BenchResult computeStats(const std::string &name, const std::vector<double> &samplesMs, verya::uint32 draws, verya::uint32 submitted, verya::uint32 culled)
{
	BenchResult r;
	r.name = name;
	r.frames = static_cast<int>(samplesMs.size());
	r.drawCalls = draws;
	r.submittedSprites = submitted;
	r.culledSprites = culled;

	double sum = 0.0;
	for (double v : samplesMs)
		sum += v;
	r.avgMs = samplesMs.empty() ? 0.0 : (sum / static_cast<double>(samplesMs.size()));
	r.fps = (r.avgMs > 1e-6) ? (1000.0 / r.avgMs) : 0.0;

	std::vector<double> sorted = samplesMs;
	std::sort(sorted.begin(), sorted.end());
	r.p50Ms = percentile(sorted, 0.50);
	r.p95Ms = percentile(sorted, 0.95);
	r.p99Ms = percentile(sorted, 0.99);
	return r;
}

} // namespace

int main(int argc, char **argv)
{
	std::string scenario = "all";
	int frames = 60;
	verya::uint32 width = 1280;
	verya::uint32 height = 720;
	std::string outJsonPath;

	for (int i = 1; i < argc; ++i)
	{
		const std::string arg = argv[i];
		if (arg == "--scenario" && i + 1 < argc)
			scenario = argv[++i];
		else if (arg == "--frames" && i + 1 < argc)
			frames = std::max(5, std::atoi(argv[++i]));
		else if (arg == "--width" && i + 1 < argc)
			width = static_cast<verya::uint32>(std::max(128, std::atoi(argv[++i])));
		else if (arg == "--height" && i + 1 < argc)
			height = static_cast<verya::uint32>(std::max(128, std::atoi(argv[++i])));
		else if (arg == "--out" && i + 1 < argc)
			outJsonPath = argv[++i];
	}

	verya::Log::instance().setGlobalLevel(verya::LogLevel::WARN);

	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = false;
	desc.appName = "VeryaBench";
	if (!rhi.initialize(desc))
	{
		std::fprintf(stderr, "verya_bench: Failed to initialize headless Vulkan context\n");
		return 1;
	}

	{
		verya::RenderPipeline2D pipeline;
		if (!pipeline.initialize(rhi.device(), rhi.commandList()))
		{
			std::fprintf(stderr, "verya_bench: Failed to initialize RenderPipeline2D\n");
			rhi.shutdown();
			return 1;
		}
		pipeline.ensureSize(width, height);

		verya::Texture2D whiteTex;
		nvrhi::CommandListHandle upCmd = rhi.device()->createCommandList();
		whiteTex.createSolidColor(rhi.device(), upCmd.Get(), 240, 240, 255, 255, "BenchSprite");
		verya::ResolvedSpriteTextures whiteResolved;
		whiteResolved.albedo = whiteTex.handle();
		whiteResolved.sampler = whiteTex.sampler();
		whiteResolved.pixelSize = verya::Vec2(32.0f, 32.0f);

		verya::SDFFont sdfFont;
		sdfFont.loadFromFile("", 28.0f, 1024);

		std::vector<BenchResult> results;
		const auto runScenario = [&](const std::string &name) {
			return scenario == "all" || scenario == name;
		};

		if (runScenario("ecs10k"))
		{
			verya::Scene scene("BenchECS10k");
			auto &reg = scene.registry();
			for (int i = 0; i < 10000; ++i)
			{
				verya::Entity e = scene.createEntity("E");
				auto &tr = reg.get<verya::Transform2DComponent>(e);
				tr.position = verya::Vec2(static_cast<float>((i % 100) * 16), static_cast<float>((i / 100) * 16));
				auto &spr = reg.emplace<verya::SpriteComponent>(e);
				spr.size = verya::Vec2(24.0f, 24.0f);
			}
			std::vector<double> samples;
			samples.reserve(static_cast<size_t>(frames));
			for (int f = 0; f < frames; ++f)
			{
				const double t0 = nowMs();
				scene.updateWorldTransforms();
				reg.each<verya::Transform2DComponent, verya::SpriteComponent>([&](verya::Entity, verya::Transform2DComponent &tr, verya::SpriteComponent &) {
					tr.position.x += 0.1f;
				});
				const double t1 = nowMs();
				samples.push_back(t1 - t0);
			}
			results.push_back(computeStats("ecs10k", samples, 0, 10000, 0));
		}

		if (runScenario("sprites10k"))
		{
			verya::Scene scene("BenchSprites10k");
			auto &reg = scene.registry();
			for (int i = 0; i < 10000; ++i)
			{
				verya::Entity e = scene.createEntity("S");
				auto &tr = reg.get<verya::Transform2DComponent>(e);
				tr.position = verya::Vec2(static_cast<float>((i % 100) * 12 - 600), static_cast<float>((i / 100) * 8 - 400));
				auto &spr = reg.emplace<verya::SpriteComponent>(e);
				spr.size = verya::Vec2(16.0f, 16.0f);
			}
			scene.updateWorldTransforms();

			verya::Camera2D cam(width, height);
			verya::RenderTarget2D rt;
			rt.create(rhi.device(), width, height, nvrhi::Format::RGBA8_UNORM, "BenchSpritesRT");

			// Warmup
			for (int w = 0; w < 3; ++w)
			{
				rhi.commandList()->open();
				pipeline.renderer().beginScene(cam);
				pipeline.renderer().submitScene(scene, [&](const verya::AssetRef &, const verya::AssetRef &) {
					return whiteResolved;
				});
				pipeline.renderer().flush(rhi.commandList(), rt.framebuffer(), true, verya::Color::black());
				rhi.commandList()->close();
				rhi.device()->executeCommandList(rhi.commandList());
				rhi.waitIdle();
			}

			std::vector<double> samples;
			samples.reserve(static_cast<size_t>(frames));
			for (int f = 0; f < frames; ++f)
			{
				const double t0 = nowMs();
				rhi.commandList()->open();
				pipeline.renderer().beginScene(cam);
				pipeline.renderer().submitScene(scene, [&](const verya::AssetRef &, const verya::AssetRef &) {
					return whiteResolved;
				});
				pipeline.renderer().flush(rhi.commandList(), rt.framebuffer(), true, verya::Color::black());
				rhi.commandList()->close();
				rhi.device()->executeCommandList(rhi.commandList());
				rhi.waitIdle();
				const double t1 = nowMs();
				samples.push_back(t1 - t0);
			}
			const auto &st = pipeline.renderer().lastStats();
			results.push_back(computeStats("sprites10k", samples, st.drawCalls, st.submittedSprites, st.culledSprites));
		}

		if (runScenario("lighting2d"))
		{
			verya::Scene scene("BenchLighting2D");
			auto &reg = scene.registry();
			for (int i = 0; i < 1500; ++i)
			{
				verya::Entity e = scene.createEntity("L");
				reg.get<verya::Transform2DComponent>(e).position = verya::Vec2(static_cast<float>((i % 50) * 24 - 600), static_cast<float>((i / 50) * 24 - 360));
				auto &spr = reg.emplace<verya::SpriteComponent>(e);
				spr.size = verya::Vec2(24.0f, 24.0f);
			}
			for (int l = 0; l < 16; ++l)
			{
				verya::Entity le = scene.createEntity("PointLight");
				reg.get<verya::Transform2DComponent>(le).position = verya::Vec2(static_cast<float>((l % 4) * 300 - 450), static_cast<float>((l / 4) * 180 - 270));
				auto &lt = reg.emplace<verya::Light2DComponent>(le);
				lt.radius = 280.0f;
				lt.intensity = 1.4f;
				lt.color = verya::Color(1.0f, 0.8f, 0.5f, 1.0f);
			}
			verya::Camera2D cam(width, height);
			verya::RenderFrameCallbacks cbs;
			cbs.resolveTexture = [&](const verya::AssetRef &, const verya::AssetRef &) { return whiteResolved; };
			cbs.defaultFont = &sdfFont;

			for (int w = 0; w < 3; ++w)
			{
				scene.updateWorldTransforms();
				rhi.commandList()->open();
				pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, static_cast<float>(w) * 0.016f, cbs);
				rhi.commandList()->close();
				rhi.device()->executeCommandList(rhi.commandList());
				rhi.waitIdle();
			}

			std::vector<double> samples;
			samples.reserve(static_cast<size_t>(frames));
			for (int f = 0; f < frames; ++f)
			{
				const double t0 = nowMs();
				scene.updateWorldTransforms();
				rhi.commandList()->open();
				pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, static_cast<float>(f) * 0.016f, cbs);
				rhi.commandList()->close();
				rhi.device()->executeCommandList(rhi.commandList());
				rhi.waitIdle();
				const double t1 = nowMs();
				samples.push_back(t1 - t0);
			}
			const auto &st = pipeline.renderer().lastStats();
			results.push_back(computeStats("lighting2d", samples, st.drawCalls, st.submittedSprites, st.culledSprites));
		}

		if (runScenario("text_sdf") && sdfFont.isLoaded())
		{
			verya::Scene scene("BenchTextSDF");
			auto &reg = scene.registry();
			for (int i = 0; i < 200; ++i)
			{
				verya::Entity te = scene.createEntity("Txt");
				reg.get<verya::Transform2DComponent>(te).position = verya::Vec2(static_cast<float>((i % 10) * 120 - 540), static_cast<float>((i / 10) * 32 - 320));
				auto &tc = reg.emplace<verya::Text2DComponent>(te);
				tc.text = "Verya 2D SDF Text Benchmark 测试 0123";
				tc.fontSize = 18.0f;
				tc.outlineWidth = 1.5f;
			}
			verya::Camera2D cam(width, height);
			verya::RenderFrameCallbacks cbs;
			cbs.resolveTexture = [&](const verya::AssetRef &, const verya::AssetRef &) { return whiteResolved; };
			cbs.defaultFont = &sdfFont;

			// Warmup caches glyph atlas on first frame
			scene.updateWorldTransforms();
			rhi.commandList()->open();
			pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, 0.0f, cbs);
			rhi.commandList()->close();
			rhi.device()->executeCommandList(rhi.commandList());
			rhi.waitIdle();

			std::vector<double> samples;
			samples.reserve(static_cast<size_t>(frames));
			for (int f = 0; f < frames; ++f)
			{
				const double t0 = nowMs();
				scene.updateWorldTransforms();
				rhi.commandList()->open();
				pipeline.renderFrame(rhi.device(), rhi.commandList(), scene, cam, 1.0f / 60.0f, static_cast<float>(f) * 0.016f, cbs);
				rhi.commandList()->close();
				rhi.device()->executeCommandList(rhi.commandList());
				rhi.waitIdle();
				const double t1 = nowMs();
				samples.push_back(t1 - t0);
			}
			results.push_back(computeStats("text_sdf", samples, 1, 200, 0));
		}

		std::printf("Verya Benchmark | GPU: %s | Viewport: %ux%u | Frames: %d\n", rhi.gpuName().c_str(), width, height, frames);
		std::printf("%-14s %9s %9s %9s %9s %9s %8s\n", "Scenario", "Avg(ms)", "P50(ms)", "P95(ms)", "P99(ms)", "FPS", "Draws");
		nlohmann::json jOut;
		jOut["gpu"] = rhi.gpuName();
		jOut["width"] = width;
		jOut["height"] = height;
		jOut["frames"] = frames;
		jOut["scenarios"] = nlohmann::json::array();

		for (const BenchResult &r : results)
		{
			std::printf("%-14s %9.3f %9.3f %9.3f %9.3f %9.1f %8u\n",
			            r.name.c_str(), r.avgMs, r.p50Ms, r.p95Ms, r.p99Ms, r.fps, r.drawCalls);
			jOut["scenarios"].push_back({
			    { "name",             r.name             },
			    { "avgMs",            r.avgMs            },
			    { "p50Ms",            r.p50Ms            },
			    { "p95Ms",            r.p95Ms            },
			    { "p99Ms",            r.p99Ms            },
			    { "fps",              r.fps              },
			    { "drawCalls",        r.drawCalls        },
			    { "submittedSprites", r.submittedSprites },
			    { "culledSprites",    r.culledSprites    }
            });
		}

		if (!outJsonPath.empty())
		{
			std::error_code ec;
			const std::filesystem::path p(outJsonPath);
			if (p.has_parent_path())
				std::filesystem::create_directories(p.parent_path(), ec);
			std::ofstream out(p, std::ios::out | std::ios::binary);
			if (out.is_open())
				out << jOut.dump(2) << "\n";
		}

		whiteTex = verya::Texture2D();
		upCmd = nullptr;
		pipeline.shutdown();
	}
	rhi.waitIdle();
	rhi.shutdown();
	return 0;
}
