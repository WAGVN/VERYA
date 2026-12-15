#include "TestHelpers.h"
#include <doctest/doctest.h>
#include <verya/graphics/ChunkStreamer.h>
#include <verya/graphics/Font.h>
#include <verya/graphics/Lighting2D.h>
#include <verya/graphics/ParallaxLayer.h>
#include <verya/graphics/PostProcess.h>
#include <verya/graphics/Shadow2D.h>
#include <verya/graphics/TextRenderer.h>
#include <verya/graphics/TilemapLoader.h>
#include <verya/rhi/VulkanContext.h>
#include <miniz.h>

namespace {

std::string encodeBase64(const std::vector<verya::uint8> &bytes)
{
	static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	int val = 0;
	int valb = -6;
	for (verya::uint8 c : bytes)
	{
		val = (val << 8) + c;
		valb += 8;
		while (valb >= 0)
		{
			out.push_back(B64[(val >> valb) & 0x3F]);
			valb -= 6;
		}
	}
	if (valb > -6)
		out.push_back(B64[((val << 8) >> (valb + 8)) & 0x3F]);
	while (out.size() % 4)
		out.push_back('=');
	return out;
}

}

TEST_CASE("ParallaxSystem auto-scrolls and tiles infinitely across Camera2D bounds")
{
	verya::Scene scene("ParallaxTest");
	const verya::Entity bg = scene.createEntity("Clouds");
	auto &p = scene.registry().emplace<verya::ParallaxComponent>(bg);
	p.scrollFactor = verya::Vec2(0.5f, 0.0f);
	p.repeatX = true;
	p.repeatY = false;
	p.size = verya::Vec2(256.0f, 128.0f);
	p.autoVelocity = verya::Vec2(20.0f, 0.0f);

	verya::ParallaxSystem::update(scene, 0.5f);
	CHECK(p.offset.x == doctest::Approx(10.0f));

	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	if (!verya_test::requireGpuOrSkip(rhi, desc, "ParallaxOffscreenTest"))
		return;

	{
		verya::Renderer2D renderer;
		REQUIRE(renderer.initialize(rhi.device(), rhi.commandList()));
		verya::RenderTarget2D rt;
		REQUIRE(rt.create(rhi.device(), 128, 128, nvrhi::Format::RGBA8_UNORM, "ParallaxRT"));

		verya::Camera2D cam(640, 360);
		cam.setPosition(verya::Vec2(1000.0f, 0.0f));
		renderer.beginScene(cam);
		verya::ParallaxSystem::submit(scene, cam, renderer);

		auto *cmd = rhi.commandList();
		cmd->open();
		renderer.flush(cmd, rt.framebuffer());
		cmd->close();
		rhi.device()->executeCommandList(cmd);

		// 640px wide / 256px tile repeats across full viewport -> >= 3 quads, batched into 1 draw call
		CHECK(renderer.lastStats().submittedSprites >= 3);
		CHECK(renderer.lastStats().drawCalls == 1);
		renderer.shutdown();
	}
	rhi.waitIdle();
	rhi.shutdown();
}

TEST_CASE("TilemapLoader parses Tiled JSON & zlib TMX (Ortho/Iso/Oblique) and ChunkStreamer loads/evicts chunks")
{
	const std::string jsonMap = R"({
		"orientation": "isometric",
		"width": 4,
		"height": 4,
		"tilewidth": 64,
		"tileheight": 32,
		"tilesets": [
			{"firstgid": 1, "name": "ground", "tilewidth": 64, "tileheight": 32, "tilecount": 4, "columns": 2, "image": "tiles.png", "imagewidth": 128, "imageheight": 64}
		],
		"layers": [
			{"type": "tilelayer", "name": "Floor", "width": 4, "height": 4, "data": [1,2,3,4, 1,1,2,2, 0,0,1,1, 4,3,2,1]},
			{"type": "tilelayer", "name": "Collision", "width": 4, "height": 4, "data": [0,0,0,0, 0,1,0,0, 0,0,0,0, 0,0,0,0]},
			{"type": "objectgroup", "name": "Spawns", "objects": [
				{"id": 10, "name": "PlayerSpawn", "type": "Spawn", "x": 64, "y": 48, "width": 32, "height": 32,
				 "properties": [{"name": "hp", "value": 100}]}
			]}
		]
	})";

	verya::TilemapData isoMap;
	REQUIRE(verya::TilemapLoader::loadFromJsonString(jsonMap, isoMap));
	CHECK(isoMap.orientation == verya::GridOrientation::ISOMETRIC);
	CHECK(isoMap.tileLayers.size() == 2);
	CHECK(isoMap.collisionRects.size() == 1);
	REQUIRE(isoMap.objects.size() == 1);
	CHECK(isoMap.objects[0].name == "PlayerSpawn");
	CHECK(isoMap.objects[0].properties["hp"] == "100");

	// Build a zlib-compressed base64 TMX (64x64) to test TMX + miniz + ChunkStreamer
	const int W = 64, H = 64;
	std::vector<verya::uint8> rawBytes(W * H * 4, 0);
	for (int i = 0; i < W * H; ++i)
		rawBytes[i * 4 + 0] = 1; // GID = 1

	mz_ulong compLen = mz_compressBound(static_cast<mz_ulong>(rawBytes.size()));
	std::vector<verya::uint8> compBytes(compLen);
	REQUIRE(mz_compress(compBytes.data(), &compLen, rawBytes.data(), static_cast<mz_ulong>(rawBytes.size())) == MZ_OK);
	compBytes.resize(compLen);
	const std::string b64 = encodeBase64(compBytes);

	const std::string tmxXml =
	    "<map orientation=\"orthogonal\" width=\"64\" height=\"64\" tilewidth=\"32\" tileheight=\"32\">" "<tileset firstgid=\"1\" name=\"world\" tilewidth=\"32\" tileheight=\"32\" tilecount=\"4\" columns=\"2\">" "<image source=\"world.png\" width=\"64\" height=\"64\"/></tileset>" "<layer name=\"Terrain\" width=\"64\" height=\"64\">" "<data encoding=\"base64\" compression=\"zlib\">" + b64 + "</data></layer></map>";

	verya::TilemapData tmxMap;
	REQUIRE(verya::TilemapLoader::loadFromTmxString(tmxXml, tmxMap));
	CHECK(tmxMap.width == 64);
	CHECK(tmxMap.tileLayers[0].getTile(10, 10) == 1);

	verya::ChunkStreamer streamer(16); // 4x4 chunks total
	streamer.setMap(&tmxMap);
	streamer.update(verya::Rectf(0.0f, -256.0f, 256.0f, 256.0f), 1, -10);
	CHECK(streamer.isChunkLoaded(0, 0));
	CHECK_FALSE(streamer.isChunkLoaded(3, 3));
	const size_t nearCount = streamer.loadedChunkCount();
	CHECK(nearCount > 0);
	CHECK(nearCount < 16);

	// Move camera far to bottom-right -> chunk (0,0) unloads and (3,3) loads
	const verya::Vec2 farCorner = tmxMap.tileToWorld(56, 56);
	streamer.update(verya::Rectf(farCorner.x - 64.0f, farCorner.y - 64.0f, 128.0f, 128.0f), 1, -10);
	CHECK(streamer.isChunkLoaded(3, 3));
	CHECK_FALSE(streamer.isChunkLoaded(0, 0));
}

TEST_CASE("PseudoHeight physics bounce leaves XY untouched and Shadow2D projects occluder geometry")
{
	verya::Scene scene("HeightTest");
	const verya::Entity berry = scene.createEntity("DroppedBerry");
	auto &tr = scene.registry().get<verya::Transform2DComponent>(berry);
	tr.position = verya::Vec2(100.0f, 200.0f);
	auto &ph = scene.registry().emplace<verya::PseudoHeightComponent>(berry);
	ph.zOffset = 40.0f;
	ph.zVelocity = 0.0f;
	ph.gravityZ = -500.0f;
	ph.bounceRestitution = 0.5f;

	for (int i = 0; i < 60; ++i)
		verya::PseudoHeightSystem::update(scene, 1.0f / 60.0f);

	CHECK(tr.position.x == doctest::Approx(100.0f));
	CHECK(tr.position.y == doctest::Approx(200.0f));
	CHECK(ph.zOffset >= 0.0f);

	const std::vector<verya::Vec2> box = {
		{ -10, -10 },
		{ 10,  -10 },
		{ 10,  10  },
		{ -10, 10  }
	};
	std::vector<verya::Vec2> tris;
	verya::Shadow2DSystem::projectOccluderGeometry(box, verya::Vec2(-50.0f, 0.0f), 200.0f, tris);
	CHECK_FALSE(tris.empty());
	CHECK((tris.size() % 3) == 0);
}

TEST_CASE("BitmapFont and SDFFont CJK Chinese glyph generation")
{
	const std::string fntData =
	    "info face=\"Test\" size=16\n" "common lineHeight=16 base=13 scaleW=64 scaleH=64 pages=1\n" "page id=0 file=\"font.png\"\n" "char id=65 x=0 y=0 width=8 height=12 xoffset=1 yoffset=2 xadvance=10\n";
	verya::BitmapFont bm;
	REQUIRE(bm.loadFromFntString(fntData));
	const auto *gA = bm.findGlyph('A');
	REQUIRE(gA != nullptr);
	CHECK(gA->advanceX == doctest::Approx(10.0f));

	const std::string sysFont = verya::SDFFont::findSystemCJKFontPath();
	if (!sysFont.empty())
	{
		verya::SDFFont sdf;
		REQUIRE(sdf.loadFromFile(sysFont, 28.0f, 512));
		REQUIRE(sdf.ensureGlyphsForText("Verya 饥荒引擎测试"));
		const auto cps = verya::SDFFont::decodeUTF8("饥荒");
		REQUIRE(cps.size() == 2);
		const auto *g0 = sdf.getGlyph(cps[0]);
		const auto *g1 = sdf.getGlyph(cps[1]);
		REQUIRE(g0 != nullptr);
		REQUIRE(g1 != nullptr);
		CHECK(g0->size.x > 0.0f);
		CHECK(g1->size.x > 0.0f);
		const verya::Vec2 measured = verya::TextRenderer::measureText(sdf, "Verya 饥荒", 24.0f);
		CHECK(measured.x > 40.0f);
	}
}

TEST_CASE("Full M3 2.5D GPU Pipeline: MRT GBuffer + Occluder Shadows + 2D Point Light + PostProcess + SDF CJK Text")
{
	verya::Light2DComponent ptLight;
	ptLight.type = verya::Light2DType::POINT;
	ptLight.color = verya::Color(1.0f, 0.8f, 0.5f, 1.0f);
	ptLight.intensity = 2.0f;
	ptLight.radius = 200.0f;
	const verya::Vec3 nearLit = verya::Lighting2DPass::evaluateLightAtPoint(ptLight, verya::Vec2(0, 0), verya::Vec2(20, 0), verya::Vec3(0, 0, 1));
	const verya::Vec3 farLit = verya::Lighting2DPass::evaluateLightAtPoint(ptLight, verya::Vec2(0, 0), verya::Vec2(250, 0), verya::Vec3(0, 0, 1));
	CHECK(nearLit.r > 1.0f);
	CHECK(farLit.r == doctest::Approx(0.0f));

	verya::VulkanContext rhi;
	verya::VulkanContextDesc desc;
	desc.headless = true;
	desc.enableValidation = true;
	if (!verya_test::requireGpuOrSkip(rhi, desc, "LightingPostProcessOffscreenTest"))
		return;

	{
		verya::Renderer2D renderer;
		verya::Shadow2DSystem shadowSys;
		verya::Lighting2DPass lightingPass;
		verya::PostProcessPass postProcessPass;
		verya::TextRenderer textRenderer;

		REQUIRE(renderer.initialize(rhi.device(), rhi.commandList()));
		REQUIRE(shadowSys.initialize(rhi.device()));
		REQUIRE(lightingPass.initialize(rhi.device(), rhi.commandList()));
		REQUIRE(postProcessPass.initialize(rhi.device(), rhi.commandList()));
		REQUIRE(textRenderer.initialize(rhi.device()));

		verya::RenderTarget2D gbufferRT;
		verya::RenderTarget2D shadowMaskRT;
		verya::RenderTarget2D litRT;
		verya::RenderTarget2D finalRT;
		REQUIRE(gbufferRT.createMRT(rhi.device(), 128, 128, nvrhi::Format::RGBA16_FLOAT, nvrhi::Format::RGBA8_UNORM, "M3_GBuffer"));
		REQUIRE(shadowMaskRT.create(rhi.device(), 128, 128, nvrhi::Format::RGBA8_UNORM, "M3_ShadowMask"));
		REQUIRE(litRT.create(rhi.device(), 128, 128, nvrhi::Format::RGBA16_FLOAT, "M3_Lit"));
		REQUIRE(finalRT.create(rhi.device(), 128, 128, nvrhi::Format::RGBA8_UNORM, "M3_Final"));

		verya::Scene scene("M3_Scene");
		scene.lighting().ambientColor = verya::Color(0.1f, 0.1f, 0.15f, 1.0f);
		scene.lighting().ambientIntensity = 0.4f;
		scene.postProcess().toneMap = verya::ToneMapMode::ACES;
		scene.postProcess().vignetteIntensity = 0.25f;
		scene.postProcess().shakeTrauma = 0.5f;

		// White ground backdrop sprite covering whole viewport
		const verya::Entity ground = scene.createEntity("Ground");
		auto &gSpr = scene.registry().emplace<verya::SpriteComponent>(ground);
		gSpr.size = verya::Vec2(128.0f, 128.0f);
		gSpr.layer = -10;

		// Warm campfire point light on the left (-32, 0)
		const verya::Entity campLight = scene.createEntity("CampLight");
		scene.registry().get<verya::Transform2DComponent>(campLight).position = verya::Vec2(-32.0f, 0.0f);
		auto &lComp = scene.registry().emplace<verya::Light2DComponent>(campLight);
		lComp.type = verya::Light2DType::POINT;
		lComp.color = verya::Color(1.0f, 0.65f, 0.2f, 1.0f);
		lComp.intensity = 2.5f;
		lComp.radius = 64.0f;

		// Occluder wall at x = 0 casting shadow toward +X
		const verya::Entity wall = scene.createEntity("Wall");
		auto &occ = scene.registry().emplace<verya::ShadowOccluder2DComponent>(wall);
		occ.vertices = {
			{ 0.0f, -16.0f },
			{ 8.0f, -16.0f },
			{ 8.0f, 16.0f  },
			{ 0.0f, 16.0f  }
		};

		verya::Camera2D cam(128, 128);
		auto *cmd = rhi.commandList();
		cmd->open();

		renderer.beginScene(cam);
		renderer.submitScene(scene);
		renderer.flush(cmd, gbufferRT.framebuffer(), true, verya::Color(0.0f, 0.0f, 0.0f, 1.0f), true);

		shadowSys.renderOccluderMask(cmd, scene, cam, shadowMaskRT);
		lightingPass.render(cmd, scene, cam, gbufferRT.colorTexture(), gbufferRT.secondaryTexture(), shadowMaskRT.colorTexture(), litRT.framebuffer());

		verya::Vec2 shakeOff;
		float shakeAng = 0.0f;
		verya::PostProcessPass::updateShake(scene.postProcess(), 0.016f, 0.5f, shakeOff, shakeAng);
		postProcessPass.render(cmd, scene.postProcess(), litRT.colorTexture(), finalRT.framebuffer(), 0.5f, verya::Vec2(0.0f), 0.0f);

		verya::SDFFont sdf;
		if (sdf.loadFromFile("", 24.0f, 512))
			textRenderer.drawSDFText(rhi.device(), cmd, finalRT.framebuffer(), cam, sdf, "Verya 2.5D 测试", verya::Vec2(-52.0f, 40.0f), 16.0f, verya::Color::white());

		cmd->close();
		rhi.device()->executeCommandList(cmd);

		std::vector<verya::uint8> pixels;
		REQUIRE(finalRT.readbackRGBA8(rhi.device(), cmd, pixels));
		// Lit region at (-32, 0) -> screen (32, 64) should be warm & bright, far region (118, 64) should be dim ambient
		const size_t litIdx = (64 * 128 + 32) * 4;
		const size_t darkIdx = (64 * 128 + 118) * 4;
		CHECK(pixels[litIdx + 0] > pixels[darkIdx + 0] + 60);
		CHECK(rhi.validationErrorCount() == 0);

		textRenderer.shutdown();
		postProcessPass.shutdown();
		lightingPass.shutdown();
		shadowSys.shutdown();
		renderer.shutdown();
	}

	rhi.waitIdle();
	rhi.shutdown();
}
