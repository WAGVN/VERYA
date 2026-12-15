#include <doctest/doctest.h>
#include <verya/ecs/Scene.h>

TEST_CASE("ECS generational entities and sparse-set component pools")
{
	verya::Registry reg;
	const verya::Entity e1 = reg.create();
	const verya::Entity e2 = reg.create();
	CHECK(reg.isAlive(e1));
	CHECK(reg.isAlive(e2));
	CHECK(reg.aliveCount() == 2);

	reg.emplace<verya::Transform2DComponent>(e1, verya::Transform2DComponent{
	                                                 { 12.0f, 34.0f },
                                                     45.0f, { 2.0f,  2.0f  }
    });
	reg.emplace<verya::PseudoHeightComponent>(e1).zOffset = 18.0f;

	CHECK(reg.has<verya::Transform2DComponent>(e1));
	CHECK(reg.get<verya::PseudoHeightComponent>(e1).zOffset == doctest::Approx(18.0f));

	reg.destroy(e1);
	CHECK_FALSE(reg.isAlive(e1));
	CHECK_FALSE(reg.has<verya::Transform2DComponent>(e1));
	CHECK(reg.aliveCount() == 1);

	const verya::Entity e3 = reg.create();
	CHECK(reg.isAlive(e3));
	CHECK(e3.index == e1.index);
	CHECK(e3.generation != e1.generation);
	CHECK_FALSE(reg.isAlive(e1));
}

TEST_CASE("Scene hierarchy destruction and lookups")
{
	verya::Scene scene("TestScene");
	const verya::Entity root = scene.createEntity("Player");
	scene.registry().get<verya::TagComponent>(root).tag = "Hero";
	const verya::Entity child = scene.createEntity("Lantern", root);
	scene.registry().emplace<verya::Light2DComponent>(child).intensity = 2.5f;

	CHECK(scene.findByName("Player") == root);
	CHECK(scene.findByTag("Hero").size() == 1);
	CHECK(scene.registry().get<verya::HierarchyComponent>(root).children.size() == 1);
	CHECK(scene.registry().get<verya::HierarchyComponent>(child).parent == root);

	scene.destroyEntity(root);
	CHECK_FALSE(scene.registry().isAlive(root));
	CHECK_FALSE(scene.registry().isAlive(child));
}
