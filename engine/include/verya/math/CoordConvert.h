#ifndef CLASS_VERYA_COORD_CONVERT
#define CLASS_VERYA_COORD_CONVERT

#include "Math2D.h"

namespace verya {

/// Projection style for 2D tilemaps and top-down coordinate helpers
enum class GridOrientation : uint8
{
	ORTHOGONAL = 0,
	ISOMETRIC,
	OBLIQUE
};

/// Pure 2D coordinate conversions: world/screen, pixel-perfect, isometric, and oblique
class CoordConvert
{
  public:
	/// Snaps a world coordinate to the nearest pixel grid step (1.0 / ppu)
	static Vec2 snapToPixelGrid(const Vec2 &worldPos, float pixelsPerUnit);

	/// Converts isometric grid coordinates (col, row) to 2D world space
	static Vec2 isoToWorld(const Vec2 &gridCoord, const Vec2 &tileSize, const Vec2 &origin = Vec2(0.0f));

	/// Converts 2D world space to fractional isometric grid coordinates (col, row)
	static Vec2 worldToIso(const Vec2 &worldPos, const Vec2 &tileSize, const Vec2 &origin = Vec2(0.0f));

	/// Converts staggered isometric grid coordinates (col, row) to 2D world space
	static Vec2 staggeredIsoToWorld(int32 col, int32 row, const Vec2 &tileSize, const Vec2 &origin = Vec2(0.0f));

	/// Converts oblique top-down grid coordinates to 2D world space with configurable X/Y shear
	static Vec2 obliqueToWorld(const Vec2 &gridCoord, const Vec2 &tileSize, const Vec2 &obliqueRatio = Vec2(0.0f, 0.75f), const Vec2 &origin = Vec2(0.0f));

	/// Converts 2D world space to oblique top-down grid coordinates
	static Vec2 worldToOblique(const Vec2 &worldPos, const Vec2 &tileSize, const Vec2 &obliqueRatio = Vec2(0.0f, 0.75f), const Vec2 &origin = Vec2(0.0f));
};

}

#endif
