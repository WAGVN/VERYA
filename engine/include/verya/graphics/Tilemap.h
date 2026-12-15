#ifndef CLASS_VERYA_TILEMAP
#define CLASS_VERYA_TILEMAP

#include <verya/core/Types.h>
#include <verya/math/CoordConvert.h>
#include <verya/math/Math2D.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace verya {

/// Single tileset atlas referenced by a Tiled TMX/JSON map
struct TilesetInfo
{
	uint32 firstGid = 1;
	uint32 tileWidth = 32;
	uint32 tileHeight = 32;
	uint32 tileCount = 0;
	uint32 columns = 1;
	uint32 imageWidth = 0;
	uint32 imageHeight = 0;
	std::string name;
	std::string imagePath;
};

/// Single tile layer storing row-major GIDs (0 = empty)
struct TileLayerData
{
	std::string name;
	int32 width = 0;
	int32 height = 0;
	float opacity = 1.0f;
	Vec2 offset{ 0.0f, 0.0f };
	bool visible = true;
	bool isCollisionLayer = false;
	std::vector<uint32> gids;

	uint32 getTile(int32 col, int32 row) const;
	void setTile(int32 col, int32 row, uint32 gid);
};

/// Object extracted from a Tiled object layer (spawners, triggers, colliders)
struct TilemapObject
{
	uint32 id = 0;
	std::string name;
	std::string type;
	Vec2 position{ 0.0f, 0.0f };
	Vec2 size{ 0.0f, 0.0f };
	bool isCollider = false;
	std::unordered_map<std::string, std::string> properties;
};

/// Parsed 2D/2.5D tilemap supporting Orthogonal, Isometric, and Oblique orientations
struct TilemapData
{
	GridOrientation orientation = GridOrientation::ORTHOGONAL;
	int32 width = 0;
	int32 height = 0;
	int32 tileWidth = 32;
	int32 tileHeight = 32;
	Vec2 obliqueRatio{ 0.0f, 0.75f };
	Vec2 origin{ 0.0f, 0.0f };

	std::vector<TilesetInfo> tilesets;
	std::vector<TileLayerData> tileLayers;
	std::vector<TilemapObject> objects;
	std::vector<Rectf> collisionRects;

	/// Computes world position for a grid cell center according to map orientation
	Vec2 tileToWorld(int32 col, int32 row) const;
	/// Converts world position back to fractional/integer tile cell coordinates
	Vec2i worldToTile(const Vec2 &worldPos) const;

	/// Resolves tileset and normalized UV rect for a global tile ID (gid)
	bool resolveGid(uint32 gid, const TilesetInfo *&outTileset, Rectf &outUvRect) const;
};

}

#endif
