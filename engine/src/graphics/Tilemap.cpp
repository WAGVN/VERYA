#include <verya/graphics/Tilemap.h>
#include <cmath>

namespace verya {

///////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS
///////////////////////////////////////////////////////////

uint32 TileLayerData::getTile(int32 col, int32 row) const
{
	if (col < 0 || row < 0 || col >= width || row >= height)
		return 0;
	const size_t idx = static_cast<size_t>(row) * static_cast<size_t>(width) + static_cast<size_t>(col);
	return (idx < gids.size()) ? gids[idx] : 0;
}

void TileLayerData::setTile(int32 col, int32 row, uint32 gid)
{
	if (col < 0 || row < 0 || col >= width || row >= height)
		return;
	const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height);
	if (gids.size() < expected)
		gids.resize(expected, 0);
	gids[static_cast<size_t>(row) * static_cast<size_t>(width) + static_cast<size_t>(col)] = gid;
}

Vec2 TilemapData::tileToWorld(int32 col, int32 row) const
{
	const Vec2 cellSize(static_cast<float>(tileWidth), static_cast<float>(tileHeight));
	const Vec2 grid(static_cast<float>(col), static_cast<float>(row));
	switch (orientation)
	{
		case GridOrientation::ISOMETRIC:
			return CoordConvert::isoToWorld(grid, cellSize, origin);
		case GridOrientation::OBLIQUE:
			return CoordConvert::obliqueToWorld(grid, cellSize, obliqueRatio, origin);
		case GridOrientation::ORTHOGONAL:
		default:
			return Vec2(
			    origin.x + (static_cast<float>(col) + 0.5f) * cellSize.x,
			    origin.y - (static_cast<float>(row) + 0.5f) * cellSize.y);
	}
}

Vec2i TilemapData::worldToTile(const Vec2 &worldPos) const
{
	const Vec2 cellSize(static_cast<float>(tileWidth), static_cast<float>(tileHeight));
	switch (orientation)
	{
		case GridOrientation::ISOMETRIC:
		{
			const Vec2 g = CoordConvert::worldToIso(worldPos, cellSize, origin);
			return Vec2i(static_cast<int32>(std::round(g.x)), static_cast<int32>(std::round(g.y)));
		}
		case GridOrientation::OBLIQUE:
		{
			const Vec2 g = CoordConvert::worldToOblique(worldPos, cellSize, obliqueRatio, origin);
			return Vec2i(static_cast<int32>(std::round(g.x)), static_cast<int32>(std::round(g.y)));
		}
		case GridOrientation::ORTHOGONAL:
		default:
		{
			const float gx = (worldPos.x - origin.x) / cellSize.x;
			const float gy = (origin.y - worldPos.y) / cellSize.y;
			return Vec2i(static_cast<int32>(std::floor(gx)), static_cast<int32>(std::floor(gy)));
		}
	}
}

bool TilemapData::resolveGid(uint32 gid, const TilesetInfo *&outTileset, Rectf &outUvRect) const
{
	const uint32 cleanGid = gid & 0x1FFFFFFFU; // Strip Tiled flip flags
	if (cleanGid == 0 || tilesets.empty())
		return false;

	const TilesetInfo *best = nullptr;
	for (const TilesetInfo &ts : tilesets)
	{
		if (cleanGid >= ts.firstGid)
		{
			if (!best || ts.firstGid > best->firstGid)
				best = &ts;
		}
	}
	if (!best || best->columns == 0 || best->tileWidth == 0 || best->tileHeight == 0)
		return false;

	const uint32 localId = cleanGid - best->firstGid;
	const uint32 col = localId % best->columns;
	const uint32 row = localId / best->columns;

	const float imgW = static_cast<float>(best->imageWidth > 0 ? best->imageWidth : best->columns * best->tileWidth);
	const uint32 rowCount = (best->tileCount > 0) ? ((best->tileCount + best->columns - 1) / best->columns) : 1;
	const float imgH = static_cast<float>(best->imageHeight > 0 ? best->imageHeight : rowCount * best->tileHeight);

	outTileset = best;
	outUvRect = Rectf(
	    static_cast<float>(col * best->tileWidth) / imgW,
	    static_cast<float>(row * best->tileHeight) / imgH,
	    static_cast<float>(best->tileWidth) / imgW,
	    static_cast<float>(best->tileHeight) / imgH);
	return true;
}

}
