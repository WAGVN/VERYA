#include <doctest/doctest.h>
#include <verya/ecs/Prefab.h>
#include <verya/ecs/SceneSerializer.h>
#include <filesystem>

TEST_CASE("SceneSerializer round-trip preserves all components and hierarchy")
{
	verya::Scene src("RoundTripScene");
	src.lighting().ambientColor = verya::Color(0.2f, 0.25f, 0.4f, 1.0f);
	src.lighting().caveMode = true;
	src.postProcess().vignetteIntensity = 0.6f;
	src.postProcess().filter = verya::FullscreenFilter::UNDERWATER;

	const verya::Entity cam = src.createEntity("MainCamera");
	auto &c = src.registry().emplace<verya::Camera2DComponent>(cam);
	c.zoom = 1.5f;
	c.pixelPerfect = true;
	c.orientation = verya::GridOrientation::ISOMETRIC;

	const verya::Entity parent = src.createEntity("Campfire");
	src.registry().get<verya::Transform2DComponent>(parent).position = verya::Vec2(120.0f, -64.0f);
	auto &spr = src.registry().emplace<verya::SpriteComponent>(parent);
	spr.texture.uuid = verya::UUID::fromSeed("campfire.png");
	spr.texture.pathHint = "assets/campfire.png";
	spr.useNineSlice = true;
	spr.nineSlice = { 4.0f, 4.0f, 4.0f, 4.0f };

	auto &ph = src.registry().emplace<verya::PseudoHeightComponent>(parent);
	ph.zOffset = 12.5f;

	const verya::Entity flame = src.createEntity("FlameLight", parent);
	auto &light = src.registry().emplace<verya::Light2DComponent>(flame);
	light.type = verya::Light2DType::POINT;
	light.radius = 320.0f;
	light.color = verya::Color(1.0f, 0.6f, 0.2f, 1.0f);

	auto &particles = src.registry().emplace<verya::ParticleEmitterComponent>(flame);
	particles.seed = 424242ULL;
	particles.rate = 35.0f;

	const std::filesystem::path sceneFile = std::filesystem::temp_directory_path() / "verya_test_scene.vscene";
	CHECK(verya::SceneSerializer::saveToFile(src, sceneFile.string()));

	verya::Scene dst;
	CHECK(verya::SceneSerializer::loadFromFile(dst, sceneFile.string()));
	CHECK(dst.name() == "RoundTripScene");
	CHECK(dst.lighting().caveMode == true);
	CHECK(dst.postProcess().filter == verya::FullscreenFilter::UNDERWATER);
	CHECK(dst.postProcess().vignetteIntensity == doctest::Approx(0.6f));

	const verya::Entity dstCam = dst.findByName("MainCamera");
	REQUIRE(dstCam.isValid());
	CHECK(dst.registry().get<verya::Camera2DComponent>(dstCam).orientation == verya::GridOrientation::ISOMETRIC);

	const verya::Entity dstParent = dst.findByName("Campfire");
	const verya::Entity dstFlame = dst.findByName("FlameLight");
	REQUIRE(dstParent.isValid());
	REQUIRE(dstFlame.isValid());
	CHECK(dst.registry().get<verya::SpriteComponent>(dstParent).texture.uuid == verya::UUID::fromSeed("campfire.png"));
	CHECK(dst.registry().get<verya::PseudoHeightComponent>(dstParent).zOffset == doctest::Approx(12.5f));
	CHECK(dst.registry().get<verya::ParticleEmitterComponent>(dstFlame).seed == 424242ULL);
	CHECK(dst.registry().get<verya::HierarchyComponent>(dstFlame).parent == dstParent);

	std::filesystem::remove(sceneFile);
}

TEST_CASE("Prefab subtree serialization and instantiation generates fresh UUIDs")
{
	verya::Scene src("PrefabAuthoring");
	const verya::Entity tree = src.createEntity("PineTree");
	const verya::UUID origTreeUuid = src.registry().get<verya::TagComponent>(tree).uuid;
	src.registry().emplace<verya::ShadowCaster2DComponent>(tree).baseSize = verya::Vec2(48.0f, 18.0f);
	const verya::Entity canopy = src.createEntity("Canopy", tree);
	src.registry().emplace<verya::PseudoHeightComponent>(canopy).zOffset = 48.0f;

	const std::string prefabStr = verya::Prefab::serializeSubtreeToString(src, tree);

	verya::Scene runtimeScene("Forest");
	const verya::Entity inst1 = verya::Prefab::instantiateFromString(runtimeScene, prefabStr);
	const verya::Entity inst2 = verya::Prefab::instantiateFromString(runtimeScene, prefabStr);
	REQUIRE(inst1.isValid());
	REQUIRE(inst2.isValid());

	const verya::UUID uuid1 = runtimeScene.registry().get<verya::TagComponent>(inst1).uuid;
	const verya::UUID uuid2 = runtimeScene.registry().get<verya::TagComponent>(inst2).uuid;
	CHECK(uuid1 != origTreeUuid);
	CHECK(uuid2 != origTreeUuid);
	CHECK(uuid1 != uuid2);

	const auto &hier1 = runtimeScene.registry().get<verya::HierarchyComponent>(inst1);
	REQUIRE(hier1.children.size() == 1);
	CHECK(runtimeScene.registry().get<verya::PseudoHeightComponent>(hier1.children[0]).zOffset == doctest::Approx(48.0f));
}
