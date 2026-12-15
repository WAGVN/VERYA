#include <verya/math/CoordConvert.h>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

Vec2 CoordConvert::snapToPixelGrid(const Vec2 &worldPos, float pixelsPerUnit)
{
	if (pixelsPerUnit <= 0.0f)
		return worldPos;
	return Vec2(
	    std::round(worldPos.x * pixelsPerUnit) / pixelsPerUnit,
	    std::round(worldPos.y * pixelsPerUnit) / pixelsPerUnit);
}

Vec2 CoordConvert::isoToWorld(const Vec2 &gridCoord, const Vec2 &tileSize, const Vec2 &origin)
{
	const float halfW = tileSize.x * 0.5f;
	const float halfH = tileSize.y * 0.5f;
	const float wx = origin.x + (gridCoord.x - gridCoord.y) * halfW;
	const float wy = origin.y + (gridCoord.x + gridCoord.y) * halfH;
	return Vec2(wx, wy);
}

Vec2 CoordConvert::worldToIso(const Vec2 &worldPos, const Vec2 &tileSize, const Vec2 &origin)
{
	const float halfW = tileSize.x * 0.5f;
	const float halfH = tileSize.y * 0.5f;
	if (halfW == 0.0f || halfH == 0.0f)
		return Vec2(0.0f);

	const float dx = worldPos.x - origin.x;
	const float dy = worldPos.y - origin.y;
	const float gx = (dx / halfW + dy / halfH) * 0.5f;
	const float gy = (dy / halfH - dx / halfW) * 0.5f;
	return Vec2(gx, gy);
}

Vec2 CoordConvert::staggeredIsoToWorld(int32 col, int32 row, const Vec2 &tileSize, const Vec2 &origin)
{
	const float xOffset = (row & 1) ? (tileSize.x * 0.5f) : 0.0f;
	const float wx = origin.x + static_cast<float>(col) * tileSize.x + xOffset;
	const float wy = origin.y + static_cast<float>(row) * (tileSize.y * 0.5f);
	return Vec2(wx, wy);
}

Vec2 CoordConvert::obliqueToWorld(const Vec2 &gridCoord, const Vec2 &tileSize, const Vec2 &obliqueRatio, const Vec2 &origin)
{
	const float wx = origin.x + gridCoord.x * tileSize.x + gridCoord.y * (tileSize.x * obliqueRatio.x);
	const float wy = origin.y + gridCoord.y * (tileSize.y * obliqueRatio.y);
	return Vec2(wx, wy);
}

Vec2 CoordConvert::worldToOblique(const Vec2 &worldPos, const Vec2 &tileSize, const Vec2 &obliqueRatio, const Vec2 &origin)
{
	const float yScale = tileSize.y * obliqueRatio.y;
	if (tileSize.x == 0.0f || yScale == 0.0f)
		return Vec2(0.0f);

	const float dx = worldPos.x - origin.x;
	const float dy = worldPos.y - origin.y;
	const float gy = dy / yScale;
	const float gx = (dx - gy * (tileSize.x * obliqueRatio.x)) / tileSize.x;
	return Vec2(gx, gy);
}

}
