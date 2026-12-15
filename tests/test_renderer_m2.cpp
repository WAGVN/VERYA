#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/graphics/Animation.h>
#include <verya/graphics/Camera2D.h>
#include <verya/graphics/Renderer2D.h>
#include <verya/graphics/SortKey.h>
#include <verya/graphics/SpriteBatch.h>
#include <verya/graphics/TextureAtlas.h>
#include <verya/rhi/VulkanContext.h>
#include <filesystem>

TEST_CASE("Camera2D world/screen round-trip, zoom, rotation, and pixel-perfect")
{
	verya::Camera2D cam(800, 600);
	cam.setPosition(verya::Vec2(100.0f, -50.0f));
	cam.setZoom(2.0f);
	cam.setRotationDeg(30.0f);

	const verya::Vec2 worldPt(145.0f, -12.0f);
	const verya::Vec2 screenPt = cam.worldToScreen(worldPt);
	const verya::Vec2 roundTrip = cam.screenToWorld(screenPt);
	CHECK(roundTrip.x == doctest::Approx(worldPt.x).epsilon(0.01));
	CHECK(roundTrip.y == doctest::Approx(worldPt.y).epsilon(0.01));

	// Camera center maps to viewport center
	const verya::Vec2 centerScreen = cam.worldToScreen(cam.position());
	CHECK(centerScreen.x == doctest::Approx(400.0f).epsilon(0.01));
	CHECK(centerScreen.y == doctest::Approx(300.0f).epsilon(0.01));

	// Pixel-perfect snapping rounds camera translation
	cam.setRotationDeg(0.0f);
	cam.setZoom(1.0f);
	cam.setPixelsPerUnit(1.0f);
	cam.setPixelPerfect(true);
	cam.setPosition(verya::Vec2(10.4f, 20.7f));
	const verya::Vec2 snappedCenter = cam.worldToScreen(verya::Vec2(10.0f, 21.0f));
	CHECK(snappedCenter.x == doctest::Approx(400.0f).epsilon(0.01));
	CHECK(snappedCenter.y == doctest::Approx(300.0f).epsilon(0.01));
}

TEST_CASE("SortKey orders by layer, then depth, then Y-up painter order")
{
	const verya::SortKey bg = verya::SortKey::make(-10, 0, -500.0f);
	const verya::SortKey upperY = verya::SortKey::make(0, 0, 100.0f);
	const verya::SortKey lowerY = verya::SortKey::make(0, 0, -100.0f);
	const verya::SortKey highDepth = verya::SortKey::make(0, 5, 500.0f);
	const verya::SortKey fg = verya::SortKey::make(10, -5, 999.0f);

	CHECK(bg < upperY);
	CHECK(upperY < lowerY);
	CHECK(lowerY < highDepth);
	CHECK(highDepth < fg);
}

TEST_CASE("SpriteBatch collapses same-texture sprites, handles UV flips, and expands 9-slice to 9 quads")
{
	verya::SpriteBatch batch;
	int dummyTexA = 1;
	int dummySampler = 2;
	auto *texA = reinterpret_cast<nvrhi::ITexture *>(&dummyTexA);
	auto *samp = reinterpret_cast<nvrhi::ISampler *>(&dummySampler);

	for (int i = 0; i < 100; ++i)
	{
		verya::SpriteDrawItem item;
		item.position = verya::Vec2(static_cast<float>(i * 10), 0.0f);
		item.size = verya::Vec2(32.0f, 32.0f);
		item.albedoTexture = texA;
		item.sampler = samp;
		item.sortKey = verya::SortKey::make(0, 0, 0.0f);
		batch.submit(item);
	}
	batch.buildBatches();

	CHECK(batch.stats().submittedSprites == 100);
	CHECK(batch.stats().emittedQuads == 100);
	CHECK(batch.stats().drawCalls == 1);

	// Test UV flipX & flipY
	batch.clear();
	verya::SpriteDrawItem flipped;
	flipped.size = verya::Vec2(64.0f, 64.0f);
	flipped.uvRect = verya::Rectf(0.2f, 0.3f, 0.4f, 0.5f);
	flipped.flipX = true;
	flipped.flipY = true;
	flipped.albedoTexture = texA;
	flipped.sampler = samp;
	batch.submit(flipped);
	batch.buildBatches();
	REQUIRE(batch.vertices().size() == 4);
	// Bottom-left vertex gets u0 = x+w (0.6), vBot = y (0.3)
	CHECK(batch.vertices()[0].uv.x == doctest::Approx(0.6f));
	CHECK(batch.vertices()[0].uv.y == doctest::Approx(0.3f));
	// Top-right vertex gets u1 = x (0.2), vTop = y+h (0.8)
	CHECK(batch.vertices()[2].uv.x == doctest::Approx(0.2f));
	CHECK(batch.vertices()[2].uv.y == doctest::Approx(0.8f));

	// Test 9-slice emits 9 quads
	batch.clear();
	verya::SpriteDrawItem panel;
	panel.size = verya::Vec2(200.0f, 120.0f);
	panel.texturePixelSize = verya::Vec2(64.0f, 64.0f);
	panel.useNineSlice = true;
	panel.nineSlice = { 16.0f, 16.0f, 16.0f, 16.0f };
	panel.albedoTexture = texA;
	panel.sampler = samp;
	batch.submit(panel);
	batch.buildBatches();

	CHECK(batch.stats().submittedSprites == 1);
	CHECK(batch.stats().emittedQuads == 9);
	CHECK(batch.vertices().size() == 36);
	CHECK(batch.indices().size() == 54);
	CHECK(batch.stats().drawCalls == 1);
}

TEST_CASE("TextureAtlas and AnimationSystem event frames")
{
	verya::TextureAtlas atlas;
	atlas.createFromGrid(128, 64, 32, 32, "walk_");
	CHECK(atlas.regionCount() == 8);
	const auto *r2 = atlas.findRegion("walk_2");
	REQUIRE(r2 != nullptr);
	CHECK(r2->uvRect.x == doctest::Approx(0.5f));
	CHECK(r2->uvRect.y == doctest::Approx(0.0f));
	CHECK(r2->uvRect.w == doctest::Approx(0.25f));
	CHECK(r2->uvRect.h == doctest::Approx(0.5f));

	const std::string animJson = R"({
		"clips": {
			"attack": {
				"playMode": "once",
				"frames": [
					{"region": "walk_0", "duration": 0.1},
					{"region": "walk_1", "duration": 0.1},
					{"region": "walk_2", "duration": 0.1}
				],
				"events": [
					{"frame": 2, "name": "attack_hit", "payload": "25"}
				]
			}
		}
	})";

	verya::AnimationLibrary lib;
	CHECK(lib.loadFromJsonString(animJson, &atlas));

	verya::Scene scene("AnimTest");
	const verya::Entity hero = scene.createEntity("Hero");
	auto &spr = scene.registry().emplace<verya::SpriteComponent>(hero);
	auto &anim = scene.registry().emplace<verya::AnimatorComponent>(hero);
	anim.currentClip = "attack";
	anim.loop = false;

	std::vector<verya::AnimationEvent> fired;
	auto cb = [&](verya::Entity, const verya::AnimationEvent &ev) { fired.push_back(ev); };

	verya::AnimationSystem::update(scene, lib, 0.12f, cb);
	CHECK(anim.frameIndex == 1);
	CHECK(fired.empty());

	verya::AnimationSystem::update(scene, lib, 0.10f, cb);
	CHECK(anim.frameIndex == 2);
	REQUIRE(fired.size() == 1);
	CHECK(fired[0].eventName == "attack_hit");
	CHECK(fired[0].payload == "25");
	CHECK(spr.uvRect.x == doctest::Approx(0.5f));

	// Once mode stops at end
	verya::AnimationSystem::update(scene, lib, 0.20f, cb);
	CHECK_FALSE(anim.playing);
}

TEST_CASE("Renderer2D offscreen GPU batching, 9-slice, sorting, and PNG screenshot")
{
	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.appName = "VeryaRenderer2DTest";
	desc.headless = true;
	desc.enableValidation = true;

	if (!verya_test::requireGpuOrSkip(rhi, desc, "Renderer2DOffscreenTest"))
		return;

	{
		verya::Renderer2D renderer;
		REQUIRE(renderer.initialize(rhi.device(), rhi.commandList()));

		verya::RenderTarget2D rt;
		REQUIRE(rt.create(rhi.device(), 128, 128, nvrhi::Format::RGBA8_UNORM, "Renderer2DTestRT"));

		verya::Camera2D cam(128, 128);
		cam.setPosition(verya::Vec2(0.0f, 0.0f));
		renderer.beginScene(cam);

		// Red sprite on left
		verya::SpriteDrawItem redItem;
		redItem.position = verya::Vec2(-32.0f, 0.0f);
		redItem.size = verya::Vec2(32.0f, 32.0f);
		redItem.tint = verya::Color::red();
		redItem.sortKey = verya::SortKey::make(0, 0, 0.0f);
		renderer.submitSprite(redItem);

		// Green 9-slice sprite on right
		verya::SpriteDrawItem greenNineSlice;
		greenNineSlice.position = verya::Vec2(32.0f, 0.0f);
		greenNineSlice.size = verya::Vec2(32.0f, 32.0f);
		greenNineSlice.texturePixelSize = verya::Vec2(16.0f, 16.0f);
		greenNineSlice.useNineSlice = true;
		greenNineSlice.nineSlice = { 4.0f, 4.0f, 4.0f, 4.0f };
		greenNineSlice.tint = verya::Color::green();
		greenNineSlice.sortKey = verya::SortKey::make(0, 0, 0.0f);
		renderer.submitSprite(greenNineSlice);

		// Blue sprite overlapping center at higher layer
		verya::SpriteDrawItem blueTop;
		blueTop.position = verya::Vec2(0.0f, 0.0f);
		blueTop.size = verya::Vec2(24.0f, 24.0f);
		blueTop.tint = verya::Color::blue();
		blueTop.sortKey = verya::SortKey::make(1, 0, 0.0f);
		renderer.submitSprite(blueTop);

		auto *cmd = rhi.commandList();
		cmd->open();
		renderer.flush(cmd, rt.framebuffer(), true, verya::Color(0.0f, 0.0f, 0.0f, 1.0f), false);
		cmd->close();
		rhi.device()->executeCommandList(cmd);

		CHECK(renderer.lastStats().submittedSprites == 3);
		CHECK(renderer.lastStats().emittedQuads == 11);
		CHECK(renderer.lastStats().drawCalls == 1);

		std::vector<verya::uint8> pixels;
		REQUIRE(rt.readbackRGBA8(rhi.device(), cmd, pixels));
		REQUIRE(pixels.size() == 128 * 128 * 4);

		auto pixelAt = [&](int x, int y) -> std::array<verya::uint8, 4> {
			const size_t idx = (static_cast<size_t>(y) * 128 + x) * 4;
			return { pixels[idx + 0], pixels[idx + 1], pixels[idx + 2], pixels[idx + 3] };
		};

		// Corner (2, 2) -> clear black
		const auto corner = pixelAt(2, 2);
		CHECK(corner[0] == 0);
		CHECK(corner[1] == 0);
		CHECK(corner[2] == 0);

		// Left (-32, 0) -> screen (32, 64) -> red
		const auto leftPx = pixelAt(32, 64);
		CHECK(leftPx[0] == 255);
		CHECK(leftPx[1] == 0);
		CHECK(leftPx[2] == 0);

		// Right (+32, 0) -> screen (96, 64) -> green
		const auto rightPx = pixelAt(96, 64);
		CHECK(rightPx[0] == 0);
		CHECK(rightPx[1] == 255);
		CHECK(rightPx[2] == 0);

		// Center (0, 0) -> screen (64, 64) -> blue
		const auto centerPx = pixelAt(64, 64);
		CHECK(centerPx[0] == 0);
		CHECK(centerPx[1] == 0);
		CHECK(centerPx[2] == 255);

		const std::filesystem::path pngPath = std::filesystem::temp_directory_path() / "verya_m2_render_test.png";
		CHECK(verya::Renderer2D::saveRenderTargetPNG(rhi.device(), cmd, rt, pngPath.string()));
		CHECK(std::filesystem::exists(pngPath));
		CHECK(std::filesystem::file_size(pngPath) > 100);
		std::error_code ec;
		std::filesystem::remove(pngPath, ec);

		CHECK(rhi.validationErrorCount() == 0);
		renderer.shutdown();
	}

	rhi.waitIdle();
	rhi.shutdown();
}
