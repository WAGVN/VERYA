#ifndef CLASS_VERYA_CHUNK_STREAMER
#define CLASS_VERYA_CHUNK_STREAMER

#include "Renderer2D.h"
#include "Tilemap.h"
#include <unordered_map>
#include <vector>

namespace verya {

struct ChunkCoord
{
	int32 cx = 0;
	int32 cy = 0;

	bool operator==(const ChunkCoord &o) const { return cx == o.cx && cy == o.cy; }
};

struct ChunkCoordHash
{
	size_t operator()(const ChunkCoord &c) const noexcept
	{
		return (static_cast<size_t>(static_cast<uint32>(c.cx)) << 32) | static_cast<uint32>(c.cy);
	}
};

/// Cached renderable tile entry inside a loaded chunk
struct ChunkTileEntry
{
	Vec2 worldPos;
	Vec2 size;
	Rectf uvRect;
	nvrhi::ITexture *texture = nullptr;
	nvrhi::ISampler *sampler = nullptr;
	SortKey sortKey;
};

struct LoadedTileChunk
{
	ChunkCoord coord;
	uint64 lastUsedFrame = 0;
	std::vector<ChunkTileEntry> tiles;
};

using TilesetTextureLookupFn = std::function<ResolvedSpriteTextures(const TilesetInfo &tileset)>;

/// Partitions large tilemaps into chunks and dynamically loads/unloads them around the camera
class ChunkStreamer
{
  public:
	explicit ChunkStreamer(int32 chunkSize = 16);

	void setMap(const TilemapData *map);
	void setChunkSize(int32 size);
	int32 chunkSize() const { return chunkSize_; }

	/// Updates active chunks around camera bounds and evicts chunks beyond activeRadiusChunks
	void update(const Rectf &cameraWorldBounds, int32 activeRadiusChunks, int16 baseSortLayer, const TilesetTextureLookupFn &lookup = nullptr);

	/// Submits all currently loaded visible chunk tiles into Renderer2D
	void submit(Renderer2D &renderer, const Vec2 &mapOffset = Vec2(0.0f)) const;

	void clear();
	size_t loadedChunkCount() const { return chunks_.size(); }
	bool isChunkLoaded(int32 cx, int32 cy) const;

  private:
	void buildChunk(const ChunkCoord &coord, int16 baseSortLayer, const TilesetTextureLookupFn &lookup);

	const TilemapData *map_ = nullptr;
	int32 chunkSize_ = 16;
	uint64 frameCounter_ = 0;
	std::unordered_map<ChunkCoord, LoadedTileChunk, ChunkCoordHash> chunks_;
};

}

#endif
