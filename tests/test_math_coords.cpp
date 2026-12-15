#include <doctest/doctest.h>
#include <verya/math/CoordConvert.h>
#include <verya/math/Math2D.h>
#include <verya/math/Random.h>

TEST_CASE("Math2D Color and Rectf operations")
{
	const verya::Color c(0.5f, 0.25f, 0.75f, 1.0f);
	const verya::Color lin = c.toLinear();
	const verya::Color back = lin.toSrgb();
	CHECK(back.r == doctest::Approx(c.r).epsilon(0.001));
	CHECK(back.g == doctest::Approx(c.g).epsilon(0.001));
	CHECK(back.b == doctest::Approx(c.b).epsilon(0.001));

	const verya::Rectf a(0.0f, 0.0f, 10.0f, 10.0f);
	const verya::Rectf b(5.0f, 5.0f, 10.0f, 10.0f);
	const verya::Rectf d(20.0f, 20.0f, 5.0f, 5.0f);
	CHECK(a.contains(verya::Vec2(5.0f, 5.0f)));
	CHECK(a.intersects(b));
	CHECK_FALSE(a.intersects(d));
}

TEST_CASE("CoordConvert pixel-perfect, isometric, and oblique")
{
	const verya::Vec2 snapped = verya::CoordConvert::snapToPixelGrid(verya::Vec2(10.3f, -4.7f), 1.0f);
	CHECK(snapped.x == doctest::Approx(10.0f));
	CHECK(snapped.y == doctest::Approx(-5.0f));

	const verya::Vec2 tileSize(64.0f, 32.0f);
	const verya::Vec2 grid(3.0f, 5.0f);
	const verya::Vec2 isoWorld = verya::CoordConvert::isoToWorld(grid, tileSize);
	const verya::Vec2 isoBack = verya::CoordConvert::worldToIso(isoWorld, tileSize);
	CHECK(isoBack.x == doctest::Approx(grid.x).epsilon(0.0001));
	CHECK(isoBack.y == doctest::Approx(grid.y).epsilon(0.0001));

	const verya::Vec2 obliqueRatio(0.25f, 0.75f);
	const verya::Vec2 oblWorld = verya::CoordConvert::obliqueToWorld(grid, tileSize, obliqueRatio);
	const verya::Vec2 oblBack = verya::CoordConvert::worldToOblique(oblWorld, tileSize, obliqueRatio);
	CHECK(oblBack.x == doctest::Approx(grid.x).epsilon(0.0001));
	CHECK(oblBack.y == doctest::Approx(grid.y).epsilon(0.0001));
}

TEST_CASE("Random determinism")
{
	verya::Random r1(987654321ULL);
	verya::Random r2(987654321ULL);
	for (int i = 0; i < 100; ++i)
		CHECK(r1.nextU32() == r2.nextU32());
}
