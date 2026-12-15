#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/ecs/Scene.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/rhi/RenderTarget2D.h>
#include <verya/rhi/VulkanContext.h>
#include <chrono>
#include <iostream>

TEST_CASE("[M6][Perf] 10,000 batched sprites CPU + Vulkan GPU benchmark")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = false;
	if (!verya_test::requireGpuOrSkip(rhi, desc, "Bench10kSprites"))
		return;

	verya::Scene scene("Bench10k");
	constexpr int TOTAL_SPRITES = 10000;
	for (int i = 0; i < TOTAL_SPRITES; ++i)
	{
		const verya::Entity e = scene.createEntity("S");
		auto &tr = scene.registry().emplace<verya::Transform2DComponent>(e);
		// First 5,000 inside camera [-600..600, -320..320]; remaining 5,000 outside view frustum
		if (i < 5000)
		{
			tr.position.x = static_cast<float>((i % 100) * 11 - 540);
			tr.position.y = static_cast<float>((i / 100) * 12 - 300);
		}
		else
		{
			tr.position.x = 5000.0f + static_cast<float>(i % 100) * 40.0f;
			tr.position.y = 5000.0f;
		}
		auto &spr = scene.registry().emplace<verya::SpriteComponent>(e);
		spr.size = verya::Vec2(24.0f, 24.0f);
		spr.layer = 0;
		spr.tint = verya::Color(0.3f, 0.8f, 0.5f, 1.0f);
	}

	{
		verya::Renderer2D renderer;
		REQUIRE(renderer.initialize(rhi.device(), rhi.commandList()));

		verya::RenderTarget2D rt;
		REQUIRE(rt.create(rhi.device(), 1280, 720, nvrhi::Format::RGBA8_UNORM, "BenchRT"));

		verya::Camera2D cam(1280, 720);
		auto *cmd = rhi.commandList();

		constexpr int FRAMES = 30;
		double totalCpuMs = 0.0;
		double totalGpuSubmitMs = 0.0;

		for (int f = 0; f < FRAMES; ++f)
		{
			const auto t0 = std::chrono::steady_clock::now();
			cmd->open();
			renderer.beginScene(cam);
			renderer.submitScene(scene);
			const auto t1 = std::chrono::steady_clock::now();
			renderer.flush(cmd, rt.framebuffer(), true, verya::Color(0.05f, 0.06f, 0.08f, 1.0f), false);
			cmd->close();
			rhi.device()->executeCommandList(cmd);
			rhi.endFrame();
			const auto t2 = std::chrono::steady_clock::now();

			totalCpuMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
			totalGpuSubmitMs += std::chrono::duration<double, std::milli>(t2 - t0).count();
		}
		rhi.waitIdle();

		const double avgSubmitMs = totalCpuMs / FRAMES;
		const double avgFrameMs = totalGpuSubmitMs / FRAMES;
		std::cout << "[BENCH][10kSprites] avgSubmit=" << avgSubmitMs << " ms, avgTotal=" << avgFrameMs
		          << " ms (~" << (avgFrameMs > 0.001 ? 1000.0 / avgFrameMs : 0.0) << " FPS)"
		          << ", submitted=" << renderer.lastStats().submittedSprites
		          << ", culled=" << renderer.lastStats().culledSprites
		          << ", drawCalls=" << renderer.lastStats().drawCalls << std::endl;

		CHECK(renderer.lastStats().submittedSprites == 5000);
		CHECK(renderer.lastStats().culledSprites == 5000);
		CHECK(renderer.lastStats().drawCalls == 1);
#ifdef NDEBUG
		CHECK(avgSubmitMs < 5.0);
#endif
		renderer.shutdown();
	}

	CHECK(rhi.validationErrorCount() == 0);
	rhi.shutdown();
}

TEST_CASE("[M6][Perf] Batched SDF Text draws 50 labels in 1 draw call")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = true;
	if (!verya_test::requireGpuOrSkip(rhi, desc, "BatchedSDFTextTest"))
		return;

	{
		verya::SDFFont font;
		if (!font.loadFromFile("", 28.0f, 1024))
			return;

		verya::TextRenderer tr;
		REQUIRE(tr.initialize(rhi.device()));

		verya::RenderTarget2D rt;
		REQUIRE(rt.create(rhi.device(), 1280, 720, nvrhi::Format::RGBA8_UNORM, "TextBatchRT"));

		verya::Camera2D cam(1280, 720);
		cam.setPosition(verya::Vec2(640.0f, -360.0f));

		auto *cmd = rhi.commandList();
		cmd->open();
		tr.beginSDFBatch();
		for (int i = 0; i < 50; ++i)
		{
			tr.submitSDFText(font, "生命 Health 100 / 理智 Sanity", verya::Vec2(32.0f, -32.0f - i * 12.0f), 16.0f, verya::Color::white());
		}
		tr.flushSDFBatch(rhi.device(), cmd, rt.framebuffer(), cam, font);
		cmd->close();
		rhi.device()->executeCommandList(cmd);
		rhi.waitIdle();

		CHECK(tr.lastDrawCalls() == 1);
		tr.shutdown();
	}

	CHECK(rhi.validationErrorCount() == 0);
	rhi.shutdown();
}
